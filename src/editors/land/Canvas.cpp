#include "StudioBridge.h"
#include "Canvas.h"
#include "land/Forest.h"
#include "RoadTool.h"
#include "WallTool.h"
#include "WalkTool.h"
#include "PatchTool.h"
#include "ScriptMap.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace studio::land {
namespace {
constexpr float edge = sdk::lastVertex * sdk::gridStep;
constexpr unsigned gridSteps[] = {1, 2, 4, 8};  // Number of terrain cells between placement anchors.
constexpr ImU32 accent = IM_COL32(78, 234, 197, 255);
constexpr ImU32 dark = IM_COL32(10, 20, 30, 218);

Point SurfaceAt(const Land& map, float x, float z) {
    x = std::clamp(x, 0.0f, edge);
    z = std::clamp(z, 0.0f, edge);
    return {x, std::max(sdk::Elevation(map.terrain, x, z), sdk::SeaLevel(map.terrain)), z};
}

ImVec2 Screen(ImVec2 pos, ImVec2 area, Point projected) {
    return {pos.x + area.x * (1 + projected.x) / 2, pos.y + area.y * (1 - projected.y) / 2};
}

std::optional<Point> GroundUnderMouse(const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area) {
    const auto mouse = ImGui::GetMousePos();
    const auto ray = view.RayAt(2 * (mouse.x - pos.x) / area.x - 1, 1 - 2 * (mouse.y - pos.y) / area.y);
    return GroundHit(map.terrain, ray.origin, ray.direction, view.nearPlane, view.farPlane);
}

bool HandlesBlocked() {
    const auto& io = ImGui::GetIO();
    return !ImGui::IsItemHovered() || io.KeyShift || io.KeyCtrl || io.KeySuper || io.WantTextInput ||
           ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle);
}

bool Dragged() {
    return ImGui::GetIO().MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] >= 16;
}

bool CancelMove() {
    return ImGui::GetIO().AppFocusLost || ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsMouseClicked(ImGuiMouseButton_Right);
}

ImVec2 TravelAxes() {
    const auto down = [](ImGuiKey arrow, ImGuiKey letter) { return ImGui::IsKeyDown(arrow) || ImGui::IsKeyDown(letter); };
    const float x = down(ImGuiKey_LeftArrow, ImGuiKey_A) - down(ImGuiKey_RightArrow, ImGuiKey_D);
    const float y = down(ImGuiKey_UpArrow, ImGuiKey_W) - down(ImGuiKey_DownArrow, ImGuiKey_S);
    return {x, y};
}

bool PlacementBlocked() {
    const auto& io = ImGui::GetIO();
    if (io.KeyMods || io.WantTextInput || io.MouseWheel || CancelMove()) return true;
    if (ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle)) return true;
    const auto [x, y] = TravelAxes();
    return x || y || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
}

void PositionBadge(ImDrawList& draw, ImVec2 pos, const char* label, ImU32 color) {
    const auto size = ImGui::CalcTextSize(label);
    const ImVec2 at{pos.x + 20, pos.y + 17};
    draw.AddRectFilled({at.x - 8, at.y - 5}, {at.x + size.x + 8, at.y + size.y + 5}, dark, 5);
    draw.AddText(at, color, label);
}

void TerrainBadge(const Land& map, Point at, const Brush& brush, ImVec2 pos) {
    const auto& ground = map.terrain;
    const auto normal = sdk::SurfaceNormal(ground, at.x, at.z);
    const auto slope = std::atan2(std::hypot(normal.x, normal.z), normal.y) * 180 / std::numbers::pi_v<float>;
    const float y = sdk::Elevation(ground, at.x, at.z);
    char label[128]{};
    if (brush.mode == BrushMode::Fertility) {
        std::snprintf(label, sizeof(label), "Fertility %+d    X %.1f    Z %.1f", map.fertility.At(at.x, at.z), at.x, at.z);
    } else if (brush.mode == BrushMode::Paint && brush.layer < PaintLayers(map).size()) {
        const auto x = sdk::NearestX(at.x), z = sdk::NearestZ(at.z);
        const auto& mask = map.masks.empty() ? PaintLayers(map)[brush.layer].coverage : map.masks[brush.layer];
        const auto index = z * sdk::resolution + x;
        const auto coverage = mask.at(index);
        const auto rgb = detail::PaintColour(map, brush.layer, index, coverage);
        std::snprintf(label, sizeof(label), "Layer %zu    %.0f%%    RGB %d %d %d    %.2f m",
                      brush.layer + 1, coverage * 100.0 / 255, rgb[0], rgb[1], rgb[2], y);
    } else {
        std::snprintf(label, sizeof(label), "X %.1f    Z %.1f    Height %.2f m    Slope %.1f°", at.x, at.z, y, slope);
    }
    PositionBadge(*ImGui::GetWindowDrawList(), pos, label, accent);
}

void Ring(ImDrawList& draw, ImVec2 p, float radius) {
    draw.AddCircle(p, radius, dark, 24, 5);
    draw.AddCircle(p, radius, accent, 24, 2);
}
}  // namespace

CameraFrame Canvas::View(const Land& map, float aspect) const {
    auto view = camera.LandFrame(target, map.scene.radius, aspect);
    view.nearPlane = 0.45f;
    return view;
}

float Canvas::GridSpacing() const {
    return snap_ ? gridSteps[gridIndex_] * sdk::gridStep : 0;
}

Point Canvas::Snap(const Land& map, Point point) const {
    if (!snap_) return point;
    const auto step = gridSteps[gridIndex_];
    // BWE placements exclude the outermost terrain vertex. Keep the last anchor inside that boundary.
    const auto last = static_cast<int>((sdk::lastVertex - 1) / step);
    const auto x = std::clamp(sdk::NearestX(point.x / step), 0, last);
    const auto z = std::clamp(sdk::NearestZ(point.z / step), 0, last);
    point.x = x * GridSpacing();
    point.z = z * GridSpacing();
    point.y = sdk::Elevation(map.terrain, point.x, point.z);
    return point;
}

void Canvas::GridControl() {
    ImGui::Checkbox("Grid snap", &snap_);
    Hint("Snap placement and road anchors to the nearest grid point. Pins and typed values stay exact.");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    char label[32];
    const auto title = [&](unsigned i) {
        std::snprintf(label, sizeof(label), "%g m", gridSteps[i] * sdk::gridStep);
        return label;
    };
    if (ImGui::BeginCombo("##spacing", title(gridIndex_))) {
        for (unsigned i = 0; i < std::size(gridSteps); ++i) {
            if (!ImGui::Selectable(title(i), gridIndex_ == i)) continue;
            gridIndex_ = i;
            snap_ = true;
        }
        ImGui::EndCombo();
    }
    Hint("Choose grid spacing in metres to enable snapping.");
}

void Canvas::Rebuild(const Land& map) {
    hits_.Build(map.scene);
    selection_.Reset(map.scene);
    drag_.reset();
    activeGizmo_ = -1;
    previewing_ = false;
    hover_.reset();
    previous_.reset();
    painting_ = networkDrag_ = overviewChanged_ = false;
    painted_ = {};
    firstVertex_ = endVertex_ = 0;
    upload_ = dirty = true;
}

void Canvas::Reset(const Land& map, bool city) {
    fertilityMask_.reset();
    std::fill(std::begin(visible), std::end(visible), true);
    visible[Index(Layer::Plans)] = false;
    Rebuild(map);
    town_ = 0;
    pin.reset();
    drag_.reset();
    snap_ = placingClick_ = false;
    gridIndex_ = 0;
    upload_ = true;
    options = {};
    options.floor = false;
    Overview(map);
    if (city) Town(map);
}

void Canvas::Overview(const Land& map) {
    camera = {};
    target = map.scene.Center();
    Top();
    selected = -1;
}

void Canvas::Top() {
    camera.orthographic = true;
    camera.pitch = std::numbers::pi_v<float> / 2;
    camera.yaw = 0;
    dirty = true;
}

void Canvas::Focus(Point p, float zoom) {
    target = p;
    camera = {};
    camera.yaw = -0.38f;
    camera.pitch = 0.77f;
    camera.zoom = zoom;
    dirty = true;
}

void Canvas::Town(const Land& map) {
    if (map.towns.empty()) return;
    const auto centre = map.towns[town_++ % map.towns.size()];
    selected = -1;
    Focus(centre, 15);
}

void Canvas::Zoom(float factor) {
    camera.zoom = std::clamp(camera.zoom * factor, 0.85f, 160.0f);
    dirty = true;
}

void Canvas::Pan(const Land& map, ImVec2 area, ImVec2 delta) {
    const float unit = 2.38f * map.scene.radius / (camera.zoom * std::min(area.x, area.y));
    const auto x = delta.x * unit;
    const auto z = -delta.y * unit / std::max(0.25f, std::sin(camera.pitch));
    const auto co = std::cos(camera.yaw), si = std::sin(camera.yaw);
    target = SurfaceAt(map, target.x + co * x + si * z, target.z - si * x + co * z);
    dirty = true;
}

void Canvas::Navigate(const Land& map, ImVec2 area) {
    const auto& io = ImGui::GetIO();
    if (io.WantTextInput || io.KeyCtrl || io.KeyAlt || io.KeySuper || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) return;
    // Reserve the arrows for travel while the map is open, leaving text editing to ImGui.
    for (auto arrow : {ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow}) {
        ImGui::Shortcut(arrow | (io.KeyShift ? ImGuiMod_Shift : 0), ImGuiInputFlags_RouteGlobal | ImGuiInputFlags_RouteOverFocused);
    }
    const auto [x, y] = TravelAxes();
    if (!x && !y) return;
    const auto speed = (io.KeyShift ? 1.4f : 0.48f) * std::min(area.x, area.y);
    const auto step = speed * std::min(0.1f, io.DeltaTime) / std::hypot(x, y);
    Pan(map, area, {x * step, y * step});
}

void Canvas::Pick(const Land& map, ImVec2 pos, ImVec2 area, bool focus) {
    const auto view = View(map, area.x / area.y);
    if (ImGui::GetIO().KeyShift) {
        pin = GroundUnderMouse(map, view, pos, area);
        return;
    }
    selected = ObjectUnderMouse(map, pos, area);
    if (!focus) return;
    if (selected >= 0) {
        Focus(map.objects[selected].at, 50);
        return;
    }
    if (const auto p = GroundUnderMouse(map, view, pos, area)) Focus(*p, 15);
}

bool Canvas::Editable(const Land& map) const {
    return selected >= 0 && static_cast<std::size_t>(selected) < map.objects.size() &&
           map.objects[selected].source && visible[Index(map.objects[selected].layer)];
}

int Canvas::ObjectUnderMouse(const Land& map, ImVec2 pos, ImVec2 area) const {
    return hits_.Pick(map, View(map, area.x / area.y), pos, area, visible, camera.zoom >= 6 ? 1 : 2);
}

Gizmo Canvas::ObjectGizmo(const Land& map, ImVec2 pos, ImVec2 area, int index) const {
    if (index < 0) return {};
    const auto& item = map.objects[index];
    if (!item.source || !visible[Index(item.layer)]) return {};
    return Gizmo::At(View(map, area.x / area.y), pos, area, item, hits_.Radius(item));
}

bool Canvas::BeginHandle(const Land& map, ImVec2 pos, ImVec2 area, bool placing) {
    const auto& io = ImGui::GetIO();
    hot_ = Handle::None;
    if (placing && !io.KeyAlt) {
        activeGizmo_ = -1;
        return false;
    }
    if (selected >= 0 || !ImGui::IsItemHovered()) activeGizmo_ = selected;
    else if (!ObjectGizmo(map, pos, area, activeGizmo_).Contains(io.MousePos)) activeGizmo_ = ObjectUnderMouse(map, pos, area);
    gizmo_ = ObjectGizmo(map, pos, area, activeGizmo_);
    if (HandlesBlocked()) return false;
    hot_ = io.KeyAlt && Editable(map) ? Handle::Move : gizmo_.Hit(io.MousePos);
    if (hot_ == Handle::None) return false;
    ImGui::SetMouseCursor(hot_ == Handle::Turn ? ImGuiMouseCursor_Hand : ImGuiMouseCursor_ResizeAll);
    if (!ImGui::IsItemClicked(ImGuiMouseButton_Left)) return false;
    selected = activeGizmo_;
    drag_ = Drag{selected, hot_, gizmo_.Bearing(io.MousePos)};
    return true;
}

// The gesture owns its initiating button until release. Esc and focus loss cancel the preview.
bool Canvas::MoveInput(const Land& map, ImVec2 pos, ImVec2 area, const MoveAction& move, bool placing) {
    if (!move) activeGizmo_ = -1;
    if (!drag_ && (!move || !BeginHandle(map, pos, area, placing))) return false;
    auto& drag = *drag_;
    if (!move || !Editable(map) || drag.index != selected || CancelMove()) drag.cancelled = true;
    Target(map, pos, area);
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) Drop(map, move);
    return true;
}

void Canvas::Target(const Land& map, ImVec2 pos, ImVec2 area) {
    auto& drag = *drag_;
    drag.destination.reset();
    drag.angle.reset();
    if (drag.cancelled || !Dragged() || !ImGui::IsItemHovered()) return;
    if (drag.kind == Handle::Turn) {
        constexpr float turn = 2 * std::numbers::pi_v<float>;
        const auto delta = std::remainder(gizmo_.Bearing(ImGui::GetMousePos()) - drag.start, turn);
        drag.angle = std::fmod(map.objects[drag.index].angle - delta, turn);
        return;
    }
    if (auto point = GroundUnderMouse(map, View(map, area.x / area.y), pos, area)) drag.destination = Snap(map, *point);
}

void Canvas::Drop(const Land& map, const MoveAction& move) {
    const auto drag = *drag_;
    drag_.reset();
    if (drag.cancelled || !ImGui::IsMouseReleased(ImGuiMouseButton_Left)) return;
    if (!drag.destination && !drag.angle) {
        if (!Dragged() && ImGui::GetIO().MouseClickedLastCount[ImGuiMouseButton_Left] == 2) Focus(map.objects[selected].at, 50);
        return;
    }
    auto pose = map.objects[selected].Current();
    if (drag.angle) pose.angle = *drag.angle;
    else {
        pose.x = drag.destination->x;
        pose.z = drag.destination->z;
    }
    move(static_cast<std::size_t>(selected), pose);
}

// Preview only the instance stream. Neither the BWE nor undo history changes before release.
void Canvas::PreviewInstance(const Land& map, SDL_GPUCommandBuffer* commands) {
    const auto* drag = drag_ && !drag_->cancelled ? &*drag_ : nullptr;
    const bool preview = drag && (drag->destination || drag->angle) && map.objects[drag->index].loaded;
    if (!preview && !previewing_) return;
    previewing_ = preview;
    dirty = true;
    if (!preview) return renderer_.UpdateInstances(commands, map.scene);
    Scene temporary;
    temporary.instances = map.scene.instances;
    const auto& object = map.objects[drag->index];
    auto& instance = temporary.instances[object.instance];
    if (drag->angle) {
        instance.cosine = std::cos(*drag->angle);
        instance.sine = std::sin(*drag->angle);
    } else {
        instance.origin = *drag->destination;
        instance.origin.y += object.source->offset;
    }
    renderer_.UpdateInstances(commands, temporary);
}

void Canvas::Preview(const Land& map, ImVec2 pos, ImVec2 area) const {
    if (!drag_ || drag_->cancelled) return;
    if (drag_->kind == Handle::Turn) {
        char yaw[128];
        const float angle = drag_->angle.value_or(map.objects[drag_->index].angle);
        std::snprintf(yaw, sizeof(yaw), "Yaw %.1f°    Release to rotate    Esc to cancel", angle * 180 / std::numbers::pi_v<float>);
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        PositionBadge(*ImGui::GetWindowDrawList(), pos, yaw, accent);
        return;
    }
    const auto& destination = drag_->destination;
    auto& draw = *ImGui::GetWindowDrawList();
    const auto view = View(map, area.x / area.y);
    const bool invalid = Dragged() && !destination;
    ImGui::SetMouseCursor(invalid ? ImGuiMouseCursor_NotAllowed : ImGuiMouseCursor_ResizeAll);
    char coords[128]{};
    if (destination) {
        const auto& item = map.objects[drag_->index];
        const auto start = view.Project(item.at);
        const auto target = Screen(pos, area, view.Project(*destination));
        if (start.z > 0) draw.AddLine(Screen(pos, area, start), target, accent, 2);
        Ring(draw, target, 12);
        draw.AddCircleFilled(target, 3, accent);
        const bool submerged = destination->y < sdk::SeaLevel(map.terrain);
        std::snprintf(coords, sizeof(coords), "X %.2f   Z %.2f   %sRelease to place   Esc to cancel",
                      destination->x, destination->z, submerged ? "Below water   " : "");
    }
    const char* label = destination ? coords : invalid ? "Outside terrain   Release to cancel" : "Drag to place   Esc to cancel";
    PositionBadge(draw, pos, label, invalid ? ImGui::ColorConvertFloat4ToU32(warning) : accent);
}

// A two-finger press on a trackpad with secondary click enabled arrives as a right drag.
void Canvas::CameraDrag(const Land& map, ImVec2 area) {
    const auto& io = ImGui::GetIO();
    const bool orbit = ImGui::IsMouseDragging(ImGuiMouseButton_Middle) || ImGui::IsMouseDragging(ImGuiMouseButton_Right);
    if (!orbit && !ImGui::IsMouseDragging(ImGuiMouseButton_Left)) return;
    if (io.KeyShift || (orbit && io.KeyCtrl)) return Pan(map, area, io.MouseDelta);
    camera.orthographic = false;
    camera.yaw = std::remainder(camera.yaw + io.MouseDelta.x * 0.008f, 2 * std::numbers::pi_v<float>);
    camera.pitch = std::clamp(camera.pitch + io.MouseDelta.y * 0.008f, 0.15f, 1.56f);
    dirty = true;
}

void Canvas::Input(const Land& map, ImVec2 pos, ImVec2 area) {
    const auto& io = ImGui::GetIO();
    Navigate(map, area);
    if (ImGui::IsItemHovered() && io.MouseWheel) Zoom(std::exp(io.MouseWheel * 0.14f));
    if (ImGui::IsItemActive()) CameraDrag(map, area);
    if (ImGui::IsItemHovered() && ImGui::IsItemDeactivated() && ImGui::IsMouseReleased(0) && !Dragged())
        Pick(map, pos, area, io.MouseClickedLastCount[0] == 2);
}

static void SnapBrush(const Canvas::Painting& tool, std::optional<Point>& hit) {
    if (!hit || !tool.brush.single) return;
    const auto x = sdk::NearestX(hit->x), z = sdk::NearestZ(hit->z);
    *hit = {sdk::Coordinate(x), sdk::Sample(tool.map.terrain, x, z), sdk::Coordinate(z)};
}

void Canvas::TrackPointer(const Land& map, ImVec2 pos, ImVec2 area) {
    if (!ImGui::IsItemHovered()) {
        hover_.reset();
        return;
    }
    // In an oblique view a rising hill intersects the same ray at a different X/Z.
    // Preserve the ground anchor until the user moves the pointer.
    const auto motion = ImGui::GetIO().MouseDelta;
    if (painting_ && hover_ && motion.x == 0 && motion.y == 0) return;
    hover_ = GroundUnderMouse(map, View(map, area.x / area.y), pos, area);
}

bool Canvas::ToolInput(const Land& map, ImVec2 pos, ImVec2 area, Painting* paint, bool placing) {
    if (!placing || paint || drag_) placingClick_ = false;
    if (drag_ || (!paint && !placing)) {
        hover_.reset();
        return false;
    }
    TrackPointer(map, pos, area);
    if (paint) {
        SnapBrush(*paint, hover_);
        if (PaintInput(*paint)) return true;
    } else PlacementInput(map);
    // Releasing a colour picker or a cancelled palette gesture must not turn into a selection or a double-click camera focus.
    return ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !ImGui::GetIO().KeyShift;
}

void Canvas::PlacementInput(const Land& map) {
    if (!hover_ || PlacementBlocked() || (ImGui::IsItemActive() && Dragged())) {
        placingClick_ = false;
        hover_.reset();
        return;
    }
    hover_ = Snap(map, *hover_);
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) placingClick_ = true;
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) return;
    if (placingClick_ && ImGui::IsItemDeactivated() && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !Dragged()) drop = hover_;
    placingClick_ = false;
}

void Canvas::Highlight(const Land& map, ImVec2 pos, ImVec2 area) {
    const auto index = selected >= 0 ? selected : activeGizmo_;
    if (index < 0) return;
    const auto& item = map.objects[index];
    if (!visible[Index(item.layer)]) return;
    const auto projected = View(map, area.x / area.y).Project(item.at);
    if (projected.z <= 0) return;
    auto point = Screen(pos, area, projected);
    auto* draw = ImGui::GetWindowDrawList();
    const auto gizmo = index == activeGizmo_ ? ObjectGizmo(map, pos, area, index) : Gizmo{};
    if (gizmo) gizmo.Draw(drag_ && drag_->angle ? *drag_->angle : item.angle, hot_, selected == index);
    else Ring(*draw, point, 10);
    const auto offset = gizmo.turns ? gizmo.radii.y + 32 : 42;
    const auto size = ImGui::CalcTextSize(item.label.c_str());
    const ImVec2 text{point.x - size.x / 2, point.y - offset};
    draw->AddRectFilled({text.x - 8, text.y - 5}, {text.x + size.x + 8, text.y + size.y + 5}, dark, 5);
    draw->AddText(text, accent, item.label.c_str());
}

void Canvas::PinOverlay(const Land& map, ImVec2 pos, ImVec2 area) const {
    if (!pin) return;
    const auto projected = View(map, area.x / area.y).Project(*pin);
    if (projected.z <= 0) return;
    auto& draw = *ImGui::GetWindowDrawList();
    const auto point = Screen(pos, area, projected);
    Ring(draw, point, 8);
    draw.AddCircleFilled(point, 3, accent);
}

void Canvas::Prepare(const Land& map, SDL_GPUCommandBuffer* commands) {
    TextureRows paint;
    if (painted_.z0 <= painted_.z1) {
        const auto rowsPerSample = map.groundTexture->height / sdk::resolution;
        paint = {map.groundTexture.get(), painted_.z0 * rowsPerSample, (painted_.z1 + 1 - painted_.z0) * rowsPerSample};
    }
    if (upload_) {
        renderer_.Upload(commands, map.scene, map.overview.get());
        upload_ = false;
    } else if (endVertex_ || paint.image) {
        renderer_.UpdateTerrain(commands, map.scene, firstVertex_, endVertex_ - firstVertex_,
                                overviewChanged_ ? map.overview.get() : nullptr, overviewChanged_ && endVertex_ ? map.water.get() : nullptr,
                                paint);
    } else if (instancesChanged_) {
        renderer_.UpdateInstances(commands, map.scene);
    }
    instancesChanged_ = overviewChanged_ = false;
    painted_ = {};
    firstVertex_ = endVertex_ = 0;
}

SDL_GPUTexture* Canvas::Play(const Land& map, SDL_GPUCommandBuffer* commands, const CameraFrame& view, const RenderLayer* player,
                            unsigned width, unsigned height) {
    Prepare(map, commands);
    dirty = true;  // The editor camera must redraw into this target on return.
    selection_.level = player || camera.zoom >= 6 ? 1 : 2;
    for (std::size_t i = 0; i < map.layers.size(); ++i)
        selection_.hidden[i] = player ? map.layers[i] == Layer::Plans : !visible[Index(map.layers[i])];
    ViewOptions world;
    world.floor = false;
    world.alignment = options.alignment;
    return renderer_.Draw(commands, map.scene, selection_, view, world, width, height, player);
}

void Canvas::Tools::Cancel() {
    if (roads) roads->tool.Cancel();
    if (walls) walls->tool.Cancel();
    if (walk) walk->tool.Cancel();
    if (patch) patch->tool.Cancel();
    if (script) script->tool.Cancel();
}

void Canvas::ScreenTools(const Land& map, ImVec2 p, ImVec2 area, const Tools& tools) {
    const auto [roads, walls, walk, patch, script] = tools;
    const auto view = View(map, area.x / area.y);
    if (roads) roads->tool.Overlay(map, view, p, area);
    else if (walls) walls->tool.Overlay(map, view, p, area);
    else if (walk) walk->tool.Overlay(map, view, p, area);
    else if (patch) patch->tool.Overlay(map, view, p, area);
    else Highlight(map, p, area);
    if (script) script->tool.Overlay(*script, map, view, p, area);
}

bool Canvas::ToolGesture(const Land& map, ImVec2 p, ImVec2 area, const Tools& tools) {
    const auto [roads, walls, walk, patch, script] = tools;
    const auto view = View(map, area.x / area.y);
    const auto hit = ImGui::IsItemHovered() ? GroundUnderMouse(map, view, p, area) : std::nullopt;
    bool owned = false;
    if (roads) {
        owned = roads->tool.Input(*this, roads->map, view, p, area, hit);
        networkDrag_ = roads->tool.Moving();
    } else if (walls) {
        walls->device = device_;
        owned = walls->tool.Input(*this, *walls, view, p, area, hit);
        networkDrag_ = walls->tool.Moving();
    } else if (walk) {
        owned = walk->tool.Input(*this, walk->map, view, p, area, hit);
        networkDrag_ = walk->tool.Moving();
    } else if (patch) {
        owned = patch->tool.Input(*this, *patch, view, p, area, hit);
        networkDrag_ = patch->tool.Moving();
    } else if (script && !script->overlayOnly) {
        owned = script->tool.Input(*this, *script, map, view, p, area, hit);
        networkDrag_ = script->tool.Moving();
    }
    return owned;
}

void Canvas::Gestures(const Land& map, ImVec2 p, ImVec2 area, const MoveAction& move, Painting* paint, bool placing, const Tools& tools) {
    ImGui::InvisibleButton("Land", area, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    if (ToolInput(map, p, area, paint, placing) || MoveInput(map, p, area, move, placing)) return;
    if (tools.roads || tools.walls || tools.walk || tools.patch || (tools.script && !tools.script->overlayOnly)) {
        if (ToolGesture(map, p, area, tools)) return;
    }
    Input(map, p, area);
}

SDL_GPUTexture* Canvas::Draw(const Land& map, SDL_GPUCommandBuffer* commands, const MoveAction& move, Painting* paint, bool placing,
                      RoadEditing* roads, WallEditing* walls, WalkEditing* walk, PatchEditing* patch, ScriptEditing* script, const ForestBrush* forest) {
    Tools tools{roads, walls, walk, patch, script};
    const auto p = ImGui::GetCursorScreenPos(), area = ImGui::GetContentRegionAvail();
    drop.reset();
    networkDrag_ = false;
    if (area.x < 1 || area.y < 1) {
        if (painting_ && paint) ReleaseStroke(*paint, true);
        tools.Cancel();
        placingClick_ = false;
        drag_.reset();
        return nullptr;
    }
    Gestures(map, p, area, move, paint, placing, tools);
    Prepare(map, commands);
    PreviewInstance(map, commands);
    const bool fertility = paint && paint->brush.mode == BrushMode::Fertility && map.fertility.Available();
    if (fertility != fertilityVisible_) dirty = true;
    fertilityVisible_ = fertility;
    RenderMap(map, commands, area, walls, walk);
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(p, {p.x + area.x, p.y + area.y}, true);
    draw->AddImage(reinterpret_cast<ImTextureID>(surface_), p, {p.x + area.x, p.y + area.y});
    ScreenTools(map, p, area, tools);
    PinOverlay(map, p, area);
    Preview(map, p, area);
    if (forest) ForestPreview(map, p, area, *forest);
    else if (hover_) BrushRing(map, p, area, paint ? &paint->brush : nullptr);
    draw->PopClipRect();
    return surface_;
}

void Canvas::Navigator(const Land& map) {
    const float size = ImGui::GetContentRegionAvail().x;
    const auto p = ImGui::GetCursorScreenPos();
    auto* draw = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton("Navigator", {size, size});
    draw->AddImageRounded(reinterpret_cast<ImTextureID>(OverviewTexture(map)), p, {p.x + size, p.y + size},
                          {1, 0}, {0, 1}, IM_COL32_WHITE, 6);
    if (ImGui::IsItemActive()) {
        const auto mouse = ImGui::GetMousePos();
        target = SurfaceAt(map, (p.x + size - mouse.x) * edge / size, (mouse.y - p.y) * edge / size);
        if (camera.zoom < 4) Focus(target, 10);
        selected = -1;
        dirty = true;
    }
    Hint("Click or drag to move the camera");
    for (const auto& town : map.towns) {
        ImVec2 centre{p.x + size - town.x * size / edge, p.y + town.z * size / edge};
        draw->AddCircleFilled(centre, 4.5f, dark);
        draw->AddCircleFilled(centre, 2.5f, IM_COL32(255, 209, 118, 255));
    }
    auto centre = ImVec2(p.x + size - target.x * size / edge, p.y + target.z * size / edge);
    Ring(*draw, centre, 7);
    const auto half = size * 0.5f / camera.zoom;
    draw->PushClipRect(p, {p.x + size, p.y + size}, true);
    draw->AddRect({centre.x - half, centre.y - half}, {centre.x + half, centre.y + half}, accent, 2);
    draw->PopClipRect();
}

void Canvas::TerrainChanged(const Sculpt& sculpt, bool complete) {
    fertilityMask_.reset();
    if (sculpt.VertexCount()) {
        const auto first = sculpt.FirstVertex();
        firstVertex_ = endVertex_ ? std::min(firstVertex_, first) : first;
        endVertex_ = std::max(endVertex_, first + sculpt.VertexCount());
    }
    if (sculpt.PaintChanged()) painted_.Merge(sculpt.PaintBounds());
    overviewChanged_ |= complete;
    dirty = true;
}

int Canvas::StrokeSamples(Point centre, const Brush& brush) {
    if (!previous_) {
        pendingDabs_ = 0;
        return 1;
    }
    // A frame stall or wake-up must not unload seconds of brush work onto one cell.
    pendingDabs_ += std::min(double(ImGui::GetIO().DeltaTime), .25) * std::clamp(holdRate, 1, 20);
    const int timed = int(pendingDabs_ + 1e-6);
    pendingDabs_ = std::max(0., pendingDabs_ - timed);
    const auto delta = centre - *previous_;
    const float spacing = brush.single ? sdk::gridStep : std::max(sdk::gridStep * 0.5f, brush.radius * 0.22f);
    const float distance = std::hypot(delta.x, delta.z);
    if (distance < spacing) return timed;
    // A fast drag still fills the gaps. A distance sample also satisfies a pending timed dab.
    const auto cells = std::max(std::abs(delta.x), std::abs(delta.z)) / sdk::gridStep;
    const int moved = brush.single ? std::max(1, int(std::round(cells))) : std::clamp(int(std::ceil(distance / spacing)), 1, 32);
    if (moved > timed) pendingDabs_ = 0;
    return std::max(moved, timed);
}

void Canvas::Stroke(Painting& tool, Point centre) {
    const int count = StrokeSamples(centre, tool.brush);
    if (!count) return;
    const auto start = previous_.value_or(centre);
    for (int i = 1; i <= count; ++i) {
        const auto p = start + (centre - start) * (static_cast<float>(i) / count);
        if (tool.sculpt.Dab(tool.map, p, tool.brush)) TerrainChanged(tool.sculpt, false);
    }
    previous_ = centre;
    hover_->y = sdk::Elevation(tool.map.terrain, centre.x, centre.z);
}

void Canvas::ReleaseStroke(Painting& tool, bool cancel) {
    if (cancel ? tool.sculpt.Cancel(tool.map) : tool.sculpt.Finish(tool.map)) TerrainChanged(tool.sculpt, true);
    previous_.reset();
    painting_ = false;
}

static void SampleBrush(Canvas::Painting& tool, Point hit) {
    auto& brush = tool.brush;
    if (brush.mode == BrushMode::Fertility) {
        brush.fertility = tool.map.fertility.At(hit.x, hit.z);
        return;
    }
    if (brush.mode != BrushMode::Paint) {
        brush.level = hit.y;
        if (brush.mode != BrushMode::Stamp && brush.mode != BrushMode::Carve) brush.mode = BrushMode::Level;
        return;
    }
    if (!CanPaint(tool.map)) return;
    const auto index = sdk::NearestZ(hit.z) * sdk::resolution + sdk::NearestX(hit.x);
    const auto mask = detail::Coverage(tool.map, index);
    if (!brush.PaintingColour()) brush.layer = detail::PickLayer(tool.map, index, mask);
    brush.colour = detail::PaintColour(tool.map, brush.layer, index, mask[brush.layer]);
    brush.channel = brush.PaintingColour() ? PaintChannel::Tint : PaintChannel::Coverage;
}

bool Canvas::PaintInput(Painting& tool) {
    if (!painting_) {
        if (!hover_ || ImGui::GetIO().KeyShift || !ImGui::IsItemClicked(0)) return false;
        if (ImGui::GetIO().KeyAlt || tool.brush.pickNext) {
            tool.brush.pickNext = false;
            SampleBrush(tool, *hover_);
            return true;
        }
        painting_ = true;
    }
    if (CancelMove()) ReleaseStroke(tool, true);
    else if (!ImGui::IsMouseDown(0)) ReleaseStroke(tool, false);
    else if (hover_) Stroke(tool, *hover_);
    else previous_.reset();
    return true;
}

static bool PointCursor(const Brush& brush) {
    return brush.single || brush.pickNext || ImGui::GetIO().KeyAlt;
}

namespace {
void ForestOutline(const Land& map, const CameraFrame& view, ImVec2 pos, ImVec2 area, Point centre, float radius, ImU32 color) {
    auto& draw = *ImGui::GetWindowDrawList();
    std::optional<ImVec2> prev;
    for (int i = 0; i <= 80; ++i) {
        const float angle = 2 * std::numbers::pi_v<float> * i / 80;
        const auto x = centre.x + radius * std::cos(angle), z = centre.z + radius * std::sin(angle);
        const auto p = view.Project(SurfaceAt(map, x, z));
        if (x < 0 || z < 0 || x >= edge || z >= edge || p.z <= 0) {
            prev.reset();
            continue;
        }
        const auto point = Screen(pos, area, p);
        if (prev) draw.AddLine(*prev, point, color, 2);
        prev = point;
    }
}
}  // namespace

void Canvas::ForestPreview(const Land& map, ImVec2 pos, ImVec2 area, const ForestBrush& forest) const {
    if (!hover_ && !pin) return;
    const Point centre = hover_ ? *hover_ : Snap(map, *pin);
    const auto trees = ScatterTrees(map, forest, centre);
    auto& draw = *ImGui::GetWindowDrawList();
    const auto view = View(map, area.x / area.y);
    constexpr ImU32 colours[] = {accent, IM_COL32(185, 231, 113, 255), IM_COL32(255, 207, 118, 255), IM_COL32(143, 193, 255, 255)};
    const auto color = trees.size() < static_cast<std::size_t>(forest.count) ? ImGui::ColorConvertFloat4ToU32(warning) : accent;
    const auto radius = forest.count > 1 ? forest.radius : 1.f;
    ForestOutline(map, view, pos, area, centre, radius, color);
    for (const auto& tree : trees) {
        const auto& pose = tree.pose;
        const auto p = view.Project(SurfaceAt(map, pose.x, pose.z));
        if (p.z <= 0) continue;
        const float size = std::clamp(pose.scale * 3.3f, 2.f, 7.f);
        draw.AddCircleFilled(Screen(pos, area, p), size + 1.5f, dark);
        draw.AddCircleFilled(Screen(pos, area, p), size, colours[tree.type % std::size(colours)]);
    }
    char label[88];
    std::snprintf(label, sizeof(label), "%zu / %d trees   %.1f m gap   %zu species", trees.size(), forest.count, forest.spacing, forest.species.size());
    PositionBadge(draw, pos, label, color);
}

void Canvas::BrushRing(const Land& map, ImVec2 pos, ImVec2 area, const Brush* brush) const {
    auto& draw = *ImGui::GetWindowDrawList();
    const auto view = View(map, area.x / area.y);
    const auto origin = Screen(pos, area, view.Project(*hover_));
    if (!brush) {
        Ring(draw, origin, 9);
        if (snap_) {
            char text[64];
            std::snprintf(text, sizeof(text), "X %g   Z %g", hover_->x, hover_->z);
            PositionBadge(draw, pos, text, accent);
        }
        return;
    }
    TerrainBadge(map, *hover_, *brush, pos);
    if (PointCursor(*brush)) return Ring(draw, origin, 7);
    std::optional<ImVec2> prev;
    constexpr int sides = 64;
    for (int i = 0; i <= sides; ++i) {
        const float angle = 2 * std::numbers::pi_v<float> * i / sides;
        const auto offset = brush->Outline(angle);
        const float x = hover_->x + offset.x, z = hover_->z + offset.z;
        const auto y = sdk::Elevation(map.terrain, std::clamp(x, 0.f, edge), std::clamp(z, 0.f, edge));
        const auto height = visible[Index(Layer::Water)] ? std::max(y, sdk::SeaLevel(map.terrain)) : y;
        const auto screen = view.Project({x, height, z});
        if (x < 0 || z < 0 || x > edge || z > edge || screen.z <= 0) {
            prev.reset();
            continue;
        }
        const auto point = Screen(pos, area, screen);
        if (prev) {
            draw.AddLine(*prev, point, dark, 4);
            draw.AddLine(*prev, point, accent, 2);
        }
        prev = point;
    }
    draw.AddCircleFilled(origin, 3, accent);
}

SDL_GPUTexture* Canvas::FertilityMask(const Fertility& layer, SDL_GPUCommandBuffer* commands) {
    if (fertilityMask_) return fertilityMask_.get();
    constexpr auto side = sdk::resolution;
    Image image{side, side, std::vector<std::uint32_t>(side * side)};
    std::ranges::transform(layer.cells, image.rgba.begin(), [](int value) {
        const auto alpha = value ? 70 + std::abs(value) : 0;
        return value < 0 ? IM_COL32(245, 129, 44, alpha) : IM_COL32(26, 218, 126, alpha);
    });
    fertilityMask_ = {UploadThumbnail(device_, commands, image), ReleaseMask{device_}};
    return fertilityMask_.get();
}

void Canvas::RenderMap(const Land& map, SDL_GPUCommandBuffer* commands, ImVec2 area, WallEditing* walls, WalkEditing* walk) {
    const auto dpi = ImGui::GetIO().DisplayFramebufferScale;
    const auto w = static_cast<unsigned>(area.x * dpi.x), h = static_cast<unsigned>(area.y * dpi.y);
    auto settings = options;
    if (walk) settings.blockedGround = walk->tool.Mask(device_, commands, map, dirty);
    if (fertilityVisible_) settings.blockedGround = FertilityMask(map.fertility, commands);
    const bool showing = settings.blockedGround != nullptr;
    if (showingMask_ != showing) dirty = true;
    showingMask_ = showing;
    // Reuse the rendered texture while the camera and layer settings are stationary.
    if (dirty || w != width_ || h != height_) {
        selection_.level = camera.zoom >= 6 ? 1 : 2;
        for (std::size_t i = 0; i < map.layers.size(); ++i) selection_.hidden[i] = !visible[Index(map.layers[i])];
        const auto layer = walls ? walls->tool.Render(commands, options) : std::nullopt;
        surface_ = renderer_.Draw(commands, map.scene, selection_, View(map, area.x / area.y), settings, w, h, layer ? &*layer : nullptr);
        width_ = w;
        height_ = h;
        dirty = false;
    }
}
}  // namespace studio::land
