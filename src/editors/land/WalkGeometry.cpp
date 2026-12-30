#include "StudioBridge.h"
#include "WalkTool.h"
#include "land/WalkMerge.h"
#include "land/WalkDetail.h"
#include "land/TraceWalk.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace studio::land {
namespace {
using Selection = WalkTool::Selection;
using Edit = WalkTool::Edit;

std::set<std::size_t> Thin(const Selection& selected, std::size_t index, std::size_t size) {
    // Start after a gap so a chain spanning the closing edge is handled as a single run.
    std::size_t start{};
    while (start < size && selected.contains({index, (start + size - 1) % size})) ++start;
    std::set<std::size_t> remove;
    std::size_t chain{};
    for (std::size_t k = 0; k < size; ++k) {
        const auto j = (start + k) % size;
        if (!selected.contains({index, j})) chain = 0;
        else if (++chain % 2 == 0 && remove.size() + 3 < size) remove.insert(j);
    }
    return remove;
}

struct Revision {
    const Selection& selection;
    Edit action;
    std::vector<WalkContour> next{};
    Selection keep{};

    void Append(const WalkContour& src, std::size_t index) {
        const auto count = src.points.size();
        const auto thin = Thin(selection, index, count);
        auto dst = src;
        dst.points.clear();
        dst.vertexIds.clear();
        for (std::size_t i = 0; i < count; ++i) {
            const bool chosen = selection.contains({index, i});
            if ((action == Edit::Delete && chosen) || (action == Edit::Thin && thin.contains(i))) continue;
            if (chosen) keep.emplace(next.size(), dst.points.size());
            dst.points.push_back(src.points[i]);
            dst.vertexIds.push_back(src.vertexIds.at(i));
            const auto j = (i + 1) % count;
            if (action != Edit::Split || !chosen || !selection.contains({index, j})) continue;
            keep.emplace(next.size(), dst.points.size());
            dst.points.push_back((src.points[i] + src.points[j]) * 0.5f);
            dst.vertexIds.push_back(newWalkId);
        }
        if (!dst.points.empty()) next.push_back(std::move(dst));
    }
};

Point Mapped(Point p, Point centre, Point from, Point to, WalkTool::Mode action) {
    if (action == WalkTool::Mode::Move) return p + (to - from);
    const auto initial = from - centre, target = to - centre, offset = p - centre;
    const float len = sdk::PlanarDistance(from, centre);
    if (len < 0.05f) throw std::runtime_error("Drag from a point away from the selection centre.");
    if (action == WalkTool::Mode::Scale) return centre + offset * (sdk::PlanarDistance(to, centre) / len);
    const float angle = std::atan2(target.z, target.x) - std::atan2(initial.z, initial.x);
    const float s = std::sin(angle), c = std::cos(angle);
    return centre + Point{offset.x * c - offset.z * s, 0, offset.x * s + offset.z * c};
}
}  // namespace

void WalkTool::Transform(const WalkData& walk, Drag& drag) {
    drag.valid = cursor.has_value();
    if (!cursor) return;
    for (auto [i, j] : selection) {
        auto point = walk.contours[i].points[j];
        drag.preview[i].points[j] = Mapped(point, drag.centre, drag.anchor, *cursor, drag.action);
    }
}

std::optional<WalkHandle> WalkTool::Active() const {
    if (selection.empty()) return {};
    const auto [i, j] = *selection.begin();
    return WalkHandle{i, j};
}

void WalkTool::Select(const WalkData& walk, std::size_t index) {
    Choose(Mode::Select);
    selection.clear();
    for (std::size_t i = 0; i < walk.contours.at(index).points.size(); ++i) selection.emplace(index, i);
}

void WalkTool::Changed(std::optional<WalkHandle> focus) {
    Cancel();
    message.clear();
    mode = Mode::Select;
    selection.clear();
    if (focus) selection.emplace(focus->contour, focus->point);
    Rebuild();
}

void WalkTool::Commit(WalkData& walk, std::vector<WalkContour> next, Selection selected) {
    const auto focus = Active();
    if (!history.Replace(walk, std::move(next), focus)) {
        message = "No change to navigation.";
        return;
    }
    Changed();
    selection = std::move(selected);
}

void WalkTool::Apply(WalkData& walk, Edit action) {
    try {
        Revision change{selection, action};
        for (std::size_t i = 0; i < walk.contours.size(); ++i) change.Append(walk.contours[i], i);
        Commit(walk, std::move(change.next), std::move(change.keep));
    } catch (const std::exception& e) {
        message = e.what();
    }
}

void WalkTool::Finish(WalkData& walk, bool cut) {
    try {
        auto next = MergeWalk(walk, draft, cut);
        Commit(walk, std::move(next), {});
        Choose(Mode::Select);
    } catch (const std::exception& e) {
        message = e.what();
    }
}

void WalkTool::Replay(WalkData& walk, bool undo) {
    Changed(undo ? history.Undo(walk) : history.Redo(walk));
}

void WalkTool::SetExternal(WalkData& walk, std::size_t index, bool external) {
    try {
        if (history.SetExternal(walk, index, external)) Changed(WalkHandle{index, 0});
    } catch (const std::exception& e) {
        message = e.what();
    }
}

void WalkTool::Coordinate(WalkData& walk, WalkHandle h, Point p) {
    try {
        if (history.Move(walk, h, p)) Changed(h);
    } catch (const std::exception& e) {
        message = e.what();
    }
}

void WalkTool::Import(WalkData& walk, std::span<const std::uint8_t> bytes) {
    if (bytes.size() > detail::maxWalkFile) throw std::runtime_error("Navigation XML exceeds 8 MiB.");
    auto incoming = ReadWalk(bytes);
    if (!incoming.error.empty()) throw std::runtime_error(incoming.error);
    // Keep the original source as the stale-file guard and prevent imported IDs from inheriting unrelated metadata.
    for (auto& ring : incoming.contours) ring.id = newWalkId;
    Commit(walk, std::move(incoming.contours), {});
}

void WalkTool::Island(Land& map, float maxSlope, float shore) {
    try {
        auto shapes = TraceWalk(map.terrain, maxSlope, shore);
        if (shapes.empty()) throw std::runtime_error("No continuous dry land found. Try a smaller shore clearance.");
        Commit(map.walk, std::move(shapes), {});
    } catch (const std::exception& e) {
        message = e.what();
    }
}
}  // namespace studio::land
