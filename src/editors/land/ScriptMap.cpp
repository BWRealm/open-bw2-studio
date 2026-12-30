#include "StudioBridge.h"
#include "ScriptMap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <utility>

namespace studio::land {
namespace {
using Editing = Canvas::ScriptEditing;
using Event = ScriptMap::Event;
using Role = challenge::PositionRole;
constexpr float edge = sdk::gridStep * sdk::lastVertex;
constexpr float radius = 11;
constexpr auto left = ImGuiMouseButton_Left;
constexpr ImU32 ink = IM_COL32(10, 16, 24, 242), paper = IM_COL32(242, 248, 250, 255);

struct Site {
    Event key;
    Role role;
    Point at;
    std::size_t offset;
    bool triple;

    bool Selected(const Editing& edit) const { return !key.bookmark && key.index == edit.selected; }
    ImU32 Colour() const {
        if (key.bookmark) return IM_COL32(96, 178, 255, 255);
        if (role == Role::CameraPosition) return IM_COL32(195, 156, 255, 255);
        if (role == Role::CameraFocus) return IM_COL32(255, 205, 96, 255);
        return IM_COL32(82, 232, 200, 255);
    }
    std::string Title(const challenge::Document& doc) const {
        const auto line = std::upper_bound(doc.lines.begin(), doc.lines.end(), offset) - doc.lines.begin();
        const auto prefix = "L" + std::to_string(line) + "   ";
        if (key.bookmark) return prefix + std::string(doc.BookmarkName(key.index));
        if (role == Role::CameraPosition) return prefix + "Camera eye";
        return prefix + (role == Role::CameraFocus ? "Camera focus" : "Marker");
    }
};

bool Before(const Event& a, const Event& b) {
    return a.bookmark == b.bookmark ? a.index < b.index : !a.bookmark;
}

bool Same(const Event& a, const Event& b) {
    return a.bookmark == b.bookmark && a.index == b.index;
}

float Separation(ImVec2 a, ImVec2 b) {
    return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y);
}

// Draw a single symbol for a stack. Click again to cycle in source order, even
// when the new selection becomes the first symbol projected on the next frame.
struct Group {
    Site site;
    ImVec2 point;
    Event first;
    std::optional<Event> next;
    unsigned count{};
    bool containsLast{};

    void Include(const Site& item, const std::optional<Event>& last) {
        if (!count || Before(item.key, first)) first = item.key;
        ++count;
        if (!last) return;
        containsLast |= Same(*last, item.key);
        if (Before(*last, item.key) && (!next || Before(item.key, *next))) next = item.key;
    }

    Event Click() const { return containsLast ? next.value_or(first) : site.key; }
};

struct Screen {
    const Ground& ground;
    const CameraFrame& view;
    ImVec2 pos, area;

    std::optional<ImVec2> Project(Point p) const {
        const auto v = view.Project(p);
        if (!(v.z > view.nearPlane && v.z < view.farPlane && std::abs(v.x) <= 1 && std::abs(v.y) <= 1)) return {};
        return ImVec2{pos.x + area.x * (1 + v.x) / 2, pos.y + area.y * (1 - v.y) / 2};
    }

    std::optional<ImVec2> Anchor(Site& item) const {
        const auto& p = item.at;
        if (!(p.x >= 0 && p.x < edge && p.z >= 0 && p.z < edge && std::isfinite(p.y))) return {};
        const auto height = sdk::Elevation(ground, p.x, p.z);
        if (!item.triple) item.at.y = height;
        // Keep the ground footprint draggable even when a camera eye is above the visible area.
        if (auto anchor = Project({p.x, height, p.z})) return anchor;
        return Project(p);
    }
};

struct Projection {
    // Keep a bounded draw list on the 16-bit ImGui back end. The current literal has priority.
    static constexpr std::size_t limit = 128, candidates = 8192;
    std::array<Group, limit> groups{};
    std::size_t size{};
    const Screen& screen;
    const std::optional<Event>& last;

    Group* Near(ImVec2 cursor, float distance) {
        Group* found{};
        float best = distance * distance;
        for (std::size_t i = 0; i < size; ++i) {
            const auto gap = Separation(groups[i].point, cursor);
            if (gap >= best) continue;
            best = gap;
            found = &groups[i];
        }
        return found;
    }

    void Add(Site item) {
        const auto anchor = screen.Anchor(item);
        if (!anchor) return;
        auto* group = Near(*anchor, 2 * radius);
        if (!group) {
            if (size >= groups.size()) return;
            group = &groups[size++];
            group->site = item;
            group->point = *anchor;
        }
        group->Include(item, last);
    }

    Projection(const Editing& edit, const Screen& projection, const std::optional<Event>& previous) : screen(projection), last(previous) {
        const auto& source = edit.doc.source;
        const auto add = [&](std::size_t i) {
            const auto& p = source.positions[i];
            const bool keep = p.hasY && (i == edit.selected ? edit.keepY : p.role == Role::CameraPosition);
            Add({{i, false, {}, keep}, p.role, {p.x, p.y, p.z}, p.begin, p.hasY});
        };
        if (edit.selected < source.positions.size()) add(edit.selected);
        for (std::size_t i = 0; i < std::min(source.positions.size(), candidates); ++i) {
            if (i != edit.selected) add(i);
        }
        for (std::size_t i = 0; i < std::min(source.bookmarks.size(), candidates); ++i) {
            const auto& b = source.bookmarks[i];
            Add({{i, true, {}, false}, Role::Marker, {b.x, b.y, b.z}, b.line.begin, true});
        }
    }

    Group* Hover() { return ImGui::IsItemHovered() ? Near(ImGui::GetMousePos(), radius) : nullptr; }
};

void Icon(ImDrawList& draw, const Site& item, ImVec2 p, bool selected, bool hot) {
    const auto [x, y] = p;
    const auto colour = item.Colour();
    if (selected || hot) draw.AddCircle(p, 12, hot ? paper : colour, 20, 2);
    draw.AddCircleFilled(p, 10, ink, 20);
    if (item.key.bookmark) {
        draw.AddRectFilled({x - 4, y - 6}, {x + 4, y + 5}, colour);
        draw.AddTriangleFilled({x - 4, y + 6}, {x, y + 2}, {x + 4, y + 6}, ink);
    } else if (item.role == Role::CameraPosition) {
        draw.AddRectFilled({x - 6, y - 4}, {x + 2, y + 4}, colour, 1);
        draw.AddTriangleFilled({x + 1, y}, {x + 6, y - 4}, {x + 6, y + 4}, colour);
    } else if (item.role == Role::CameraFocus) {
        draw.AddCircle(p, 4, colour, 12, 2);
        draw.AddLine({x - 7, y}, {x + 7, y}, colour);
        draw.AddLine({x, y - 7}, {x, y + 7}, colour);
    } else {
        draw.AddTriangleFilled({x - 5, y}, {x + 5, y}, {x, y + 7}, colour);
        draw.AddCircleFilled({x, y - 2}, 5, colour, 16);
        draw.AddCircleFilled({x, y - 2}, 2, ink, 12);
    }
}

void Stem(ImDrawList& draw, const Screen& screen, const Site& item, ImVec2 ground) {
    if (!item.triple) return;
    const auto high = screen.Project(item.at);
    if (!high || Separation(ground, *high) < radius * radius) return;
    draw.AddLine(ground, *high, ink, 3);
    draw.AddLine(ground, *high, item.Colour());
    draw.AddCircleFilled(*high, 4, ink);
    draw.AddCircleFilled(*high, 2, item.Colour());
}

void Label(const Screen& screen, const Site& item, ImVec2 p, const challenge::Document& doc, std::string note) {
    auto& draw = *ImGui::GetWindowDrawList();
    const auto text = item.Title(doc);
    const auto title = ImGui::CalcTextSize(text.c_str());
    const auto info = ImGui::CalcTextSize(note.c_str());
    const auto width = std::max(title.x, info.x) + 18;
    const auto height = title.y + (note.empty() ? 0 : info.y + 3) + 10;
    const auto leftEdge = screen.pos.x + 4;
    const auto x = std::clamp(p.x - width / 2, leftEdge, std::max(leftEdge, screen.pos.x + screen.area.x - width - 4));
    const auto y = p.y > screen.pos.y + height + 20 ? p.y - height - 16 : p.y + 16;
    draw.AddRectFilled({x, y}, {x + width, y + height}, ink, 5);
    draw.AddText({x + 9, y + 5}, item.Colour(), text.c_str());
    if (!note.empty()) draw.AddText({x + 9, y + 8 + title.y}, paper, note.c_str());
}

bool Modified() {
    const auto& io = ImGui::GetIO();
    return io.KeyShift || io.KeyCtrl || io.KeyAlt || io.KeySuper ||
           ImGui::IsMouseDown(ImGuiMouseButton_Middle) || ImGui::IsMouseDown(ImGuiMouseButton_Right);
}

void Describe(const Editing& edit, const Screen& screen, const Group& group, bool hovered) {
    const auto& item = group.site;
    std::string note;
    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        note = ChallengePosition(item.at, item.triple);
        if (group.count > 1) note += "\n" + std::to_string(group.count) + " here   ·   Click to cycle";
    }
    Label(screen, item, group.point, edit.doc, note);
}

void DrawSites(const Editing& edit, Projection& projection, bool dragging) {
    auto& draw = *ImGui::GetWindowDrawList();
    const auto* hover = edit.overlayOnly || dragging || Modified() ? nullptr : projection.Hover();
    const Group* label = hover;
    for (std::size_t i = 0; i < projection.size; ++i) {
        const auto& group = projection.groups[i];
        const bool current = group.site.Selected(edit);
        if (current && !label) label = &group;
        if (current || hover == &group) Stem(draw, projection.screen, group.site, group.point);
        Icon(draw, group.site, group.point, current, hover == &group);
        if (group.count > 1) draw.AddCircleFilled({group.point.x + 8, group.point.y - 8}, 3, paper);
    }
    if (!dragging && label) Describe(edit, projection.screen, *label, hover != nullptr);
}

void Preview(const Editing& edit, Projection& projection, const Event& marker) {
    if (marker.index >= edit.doc.source.positions.size() || !marker.destination) return;
    const auto& p = edit.doc.source.positions[marker.index];
    Site item{marker, p.role, *marker.destination, p.begin, p.hasY};
    const auto at = projection.screen.Anchor(item);
    if (!at) return;
    auto& draw = *ImGui::GetWindowDrawList();
    Site source{marker, p.role, {p.x, p.y, p.z}, p.begin, p.hasY};
    if (auto origin = projection.screen.Anchor(source)) {
        draw.AddLine(*origin, *at, ink, 4);
        draw.AddLine(*origin, *at, item.Colour(), 2);
    }
    Stem(draw, projection.screen, item, *at);
    Icon(draw, item, *at, true, true);
    auto note = ChallengePosition(item.at, item.triple);
    if (marker.keepY) note += "   ·   Keep Y";
    Label(projection.screen, item, *at, edit.doc, note);
}
}  // namespace

void ScriptMap::Cancel() {
    drag_.reset();
    pending_.reset();
    last_.reset();
}

std::optional<ScriptMap::Event> ScriptMap::Take() {
    return std::exchange(pending_, std::nullopt);
}

void ScriptMap::Release(const challenge::Document& doc) {
    const bool valid = ImGui::IsMouseReleased(left) && ImGui::IsItemHovered() && drag_->revision == std::hash<std::string>{}(doc.text);
    const auto& d = *drag_;
    if (valid && !d.cancelled && (!d.moved || d.marker.destination)) {
        pending_ = d.moved ? d.marker : d.click;
        last_ = pending_;
    }
    drag_.reset();
}

void ScriptMap::UpdateDrag(Canvas& canvas, const Land& map, std::optional<Point> hit) {
    auto& d = *drag_;
    if (Modified() || ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::GetIO().AppFocusLost) d.cancelled = true;
    if (ImGui::GetIO().MouseDragMaxDistanceSqr[left] >= 16) d.moved = true;
    d.marker.destination.reset();
    if (d.moved && !d.cancelled && hit && !d.marker.bookmark) {
        auto at = canvas.Snap(map, *hit);
        if (d.marker.keepY) at.y = d.original.y;
        d.marker.destination = at;
    }
}

bool ScriptMap::Input(Canvas& canvas, const Editing& edit, const Land& map, const CameraFrame& view,
                      ImVec2 pos, ImVec2 area, std::optional<Point> hit) {
    if (edit.overlayOnly) return false;
    if (!drag_) {
        if (!ImGui::IsItemClicked(left) || Modified()) return false;
        const Screen screen{map.terrain, view, pos, area};
        Projection projection(edit, screen, last_);
        const auto* group = projection.Hover();
        if (!group) return false;
        drag_ = Drag{group->site.key, group->Click(), group->site.at, std::hash<std::string>()(edit.doc.text)};
    }
    UpdateDrag(canvas, map, hit);
    if (!ImGui::IsMouseDown(left)) Release(edit.doc);
    return true;
}

void ScriptMap::Overlay(const Editing& edit, const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area) {
    if (edit.overlayOnly && drag_) Cancel();
    const Screen screen{map.terrain, view, pos, area};
    Projection projection(edit, screen, last_);
    DrawSites(edit, projection, Moving());
    if (!drag_ || drag_->cancelled || !drag_->moved) return;
    ImGui::SetMouseCursor(drag_->marker.destination ? ImGuiMouseCursor_ResizeAll : ImGuiMouseCursor_NotAllowed);
    Preview(edit, projection, drag_->marker);
}
}  // namespace studio::land
