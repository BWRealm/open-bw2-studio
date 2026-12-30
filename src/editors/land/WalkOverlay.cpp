#include "StudioBridge.h"
#include "WalkTool.h"
#include "rendering/Renderer.h"

#include <algorithm>
#include <cmath>

namespace studio::land {
namespace {
using Screen = WalkTool::Screen;
constexpr auto outline = IM_COL32(9, 24, 33, 215);
constexpr auto outside = IM_COL32(94, 240, 200, 255), inside = IM_COL32(255, 152, 106, 255);
constexpr auto highlight = IM_COL32(255, 221, 139, 255);
bool Visible(const Screen& screen, ImVec2 p) {
    return p.x >= screen.origin.x - 6 && p.y >= screen.origin.y - 6 &&
           p.x <= screen.origin.x + screen.area.x + 6 && p.y <= screen.origin.y + screen.area.y + 6;
}

void Dot(ImDrawList& draw, ImVec2 p, ImU32 color, float size) {
    draw.AddCircleFilled(p, size + 1.5f, outline, 12);
    draw.AddCircleFilled(p, size, color, 12);
}

void Edge(const Land& map, const Screen& screen, Point a, Point b, ImU32 ink) {
    const int steps = screen.view.perspective ? std::clamp(int(sdk::PlanarDistance(a, b) / sdk::gridStep), 1, 256) : 1;
    auto previous = screen.Project(map, a);
    auto* draw = ImGui::GetWindowDrawList();
    for (int i = 1; i <= steps; ++i) {
        const auto q = screen.Project(map, a + (b - a) * (float(i) / steps));
        if (previous && q) {
            draw->AddLine(*previous, *q, outline, 3.5f);
            draw->AddLine(*previous, *q, ink, 1.8f);
        }
        previous = q;
    }
}

float Separation(std::optional<ImVec2> a, std::optional<ImVec2> b) {
    if (!a || !b) return 0;
    return std::hypot(b->x - a->x, b->y - a->y);
}

bool NearCursor(ImVec2 p) {
    const auto mouse = ImGui::GetMousePos();
    return std::hypot(p.x - mouse.x, p.y - mouse.y) < 26;
}

// A traced coast can have thousands of points. Keep the entire outline and hit-test every
// vertex, but only draw individual handles where they fit or the pointer is inspecting them.
void HandleDot(const Screen& screen, std::optional<ImVec2> p, bool spaced, bool selected, std::size_t count, ImU32 color) {
    if (!p || !Visible(screen, *p)) return;
    if (spaced || NearCursor(*p) || (selected && count < 16))
        Dot(*ImGui::GetWindowDrawList(), *p, selected ? highlight : color, selected ? 4.5f : 2.8f);
}

void Ring(const WalkTool& tool, const Land& map, const Screen& screen, const WalkContour& ring, std::size_t index) {
    const auto color = ring.external ? outside : inside;
    const auto& points = ring.points;
    auto& draw = *ImGui::GetWindowDrawList();
    auto previous = screen.Project(map, points.back());
    auto current = screen.Project(map, points.front());
    for (std::size_t j = 0; j < points.size(); ++j) {
        const auto n = (j + 1) % points.size();
        const auto next = screen.Project(map, points[n]);
        const bool selected = tool.selection.contains({index, j});
        const auto line = selected && tool.selection.contains({index, n}) ? highlight : color;
        const auto distance = Separation(current, next);
        if (current && next && distance < 12) draw.AddLine(*current, *next, line, 1.2f);
        else Edge(map, screen, points[j], points[n], line);
        const bool spaced = distance >= 12 && Separation(previous, current) >= 12;
        HandleDot(screen, current, spaced, selected, tool.selection.size(), color);
        previous = current;
        current = next;
    }
}

void Draft(const WalkTool& tool, const Land& map, const Screen& screen) {
    const auto color = tool.mode == WalkTool::Mode::Add ? outside : inside;
    auto& draw = *ImGui::GetWindowDrawList();
    Point previous = tool.draft.front();
    for (const auto& point : tool.draft) {
        if (sdk::PlanarDistanceSquared(previous, point)) Edge(map, screen, previous, point, color);
        previous = point;
    }
    if (tool.cursor) {
        Edge(map, screen, previous, *tool.cursor, color);
        if (tool.draft.size() > 1) Edge(map, screen, *tool.cursor, tool.draft.front(), highlight);
    }
    for (std::size_t i = 0; i < tool.draft.size(); ++i) {
        if (auto q = screen.Project(map, tool.draft[i])) Dot(draw, *q, i ? color : highlight, i ? 3.5f : 6);
    }
}

void SelectionBox(ImVec2 a, ImVec2 b) {
    const ImVec2 low{std::min(a.x, b.x), std::min(a.y, b.y)};
    const ImVec2 high{std::max(a.x, b.x), std::max(a.y, b.y)};
    auto& draw = *ImGui::GetWindowDrawList();
    draw.AddRectFilled(low, high, IM_COL32(93, 240, 200, 40));
    draw.AddRect(low, high, outside);
}
}  // namespace

std::optional<ImVec2> WalkTool::Screen::Project(const Land& map, Point p) const {
    constexpr float last = sdk::lastVertex * sdk::gridStep;
    p.y = sdk::Elevation(map.terrain, std::clamp(p.x, 0.f, last), std::clamp(p.z, 0.f, last));
    const auto q = view.Project(p);
    if (q.z < view.nearPlane) return {};
    return ImVec2{origin.x + area.x * (1 + q.x) / 2, origin.y + area.y * (1 - q.y) / 2};
}

SDL_GPUTexture* WalkTool::Mask(SDL_GPUDevice* device, SDL_GPUCommandBuffer* commands, const Land& map, bool& dirty) {
    if (!map.walk.error.empty()) return nullptr;
    if (largeUnits && !obstacles) obstacles.emplace(map);
    if (!shade) return nullptr;
    if (stale_) {
        Release release{device};
        auto image = largeUnits ? obstacles->Overlay(bodyRadius) : WalkCoverage(map.walk);
        mask_ = {UploadThumbnail(device, commands, image), release};
        stale_ = false;
        dirty = true;
    }
    return mask_.get();
}

void WalkTool::Overlay(const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area) {
    const Screen screen{view, pos, area};
    const auto& rings = drag_ && drag_->valid ? drag_->preview : map.walk.contours;
    for (std::size_t i = 0; i < rings.size(); ++i) Ring(*this, map, screen, rings[i], i);
    if (!draft.empty()) Draft(*this, map, screen);
    if (drag_ && drag_->action == Mode::Select && drag_->moved) SelectionBox(drag_->start, ImGui::GetMousePos());
    if (hot_ && !Moving()) {
        const auto p = rings.at(hot_->contour).points.at(hot_->point);
        if (auto q = screen.Project(map, p)) ImGui::GetWindowDrawList()->AddCircle(*q, 8, highlight, 18, 2);
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
}
}  // namespace studio::land
