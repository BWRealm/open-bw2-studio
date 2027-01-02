#include "StudioBridge.h"
#include "Play.h"

#include "assets/Dialog.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace studio::land {
namespace {
using creature::Action;
constexpr SDL_DialogFileFilter creatureFiles{"Creature project, binary glTF or FBX", "bwcreature;glb;fbx"};
constexpr float header = 56, footer = 35;
constexpr float edge = sdk::gridStep * sdk::lastVertex;

template<class T> bool Ready(const std::future<T>& job) {
    return job.valid() && job.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

bool Popup() {
    return ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
}

bool Down(ImGuiKey key, ImGuiKey arrow) {
    ImGui::Shortcut(arrow | (ImGui::GetIO().KeyShift ? ImGuiMod_Shift : 0), ImGuiInputFlags_RouteGlobal | ImGuiInputFlags_RouteOverFocused);
    return ImGui::IsKeyDown(key) || ImGui::IsKeyDown(arrow);
}

void ButtonLine() {
    ImGui::SameLine();
    ImGui::SetCursorPosY(12);
}

bool SameChoice(const creature::ChoiceEntry& a, const creature::ChoiceEntry& b) {
    return a.file == b.file && (!a.file.empty() || a.name == b.name);
}
}  // namespace

PlaySession::PlaySession(SDL_GPUDevice* device, const Library& library, const Land& map, Point start, std::optional<float> radius)
    : library_(library), map_(map), travel_(map, start, radius), actor_(device), roster_(creature::Roster(library)) {
    auto custom = std::ranges::find_if(roster_, [](const auto& entry) { return !entry.file.empty(); });
    if (!roster_.empty()) Select(custom == roster_.end() ? roster_.front() : *custom);
}

void PlaySession::Select(const creature::ChoiceEntry& entry) {
    if (pending_.valid()) return;
    requested_ = entry;
    pending_ = std::async(std::launch::async, [entry, &library = library_] { return creature::Player::Load(entry, library); });
    status_ = "Loading " + entry.name + "...";
}

void PlaySession::Accept(creature::Player player) {
    selection_.Reset(player.Model());
    player_ = std::move(player);
    action_ = Action::Idle;
    elapsed_ = 0;
    upload_ = true;
    status_.clear();
    current_ = requested_;
    const auto match = [&](const auto& entry) { return SameChoice(entry, current_); };
    if (!std::ranges::any_of(roster_, match)) {
        if (!player_->Model().title.empty()) current_.name = player_->Model().title;
        local_.push_back(current_);
        roster_.push_back(current_);
    }
}

// Reopen the list to pick up projects installed by Creature Editor while Play is running.
void PlaySession::Refresh() {
    try {
        auto entries = creature::Roster(library_);
        for (const auto& entry : local_) {
            if (std::ranges::find(entries, entry.file, &creature::ChoiceEntry::file) == entries.end()) entries.push_back(entry);
        }
        roster_ = std::move(entries);
    } catch (const std::exception& error) {
        status_ = error.what();
    }
}

void PlaySession::Poll(std::string file) {
    try {
        if (Ready(pending_)) Accept(pending_.get());
        if (Ready(dialog_)) file = dialog_.get();
        if (file.empty() || pending_.valid()) return;
        const auto path = Path(file);
        const auto type = Key(Utf8(path.extension()));
        if (type != ".glb" && type != ".fbx" && type != ".bwcreature") throw std::runtime_error("Drop a .bwcreature, .glb or .fbx file in Play mode.");
        Select({Utf8(path.stem()), path});
    } catch (const std::exception& error) {
        status_ = error.what();
    }
}

void PlaySession::Choose(bool custom) {
    bool first = true;
    for (std::size_t i = 0; i < roster_.size(); ++i) {
        const auto& entry = roster_[i];
        if (entry.file.empty() == custom) continue;
        if (first) Label(custom ? "CUSTOM" : "GAME CREATURES", 13, mint);
        first = false;
        ImGui::PushID(static_cast<int>(i));
        const bool activeEntry = player_ && SameChoice(entry, current_);
        if (ImGui::Selectable("##creature", activeEntry, 0, {0, 25})) Select(entry);
        const auto pos = ImGui::GetItemRectMin();
        RowText({pos.x + 9, pos.y + 6}, ImGui::GetItemRectSize().x - 18, entry.name, activeEntry ? mint : ImGui::GetStyleColorVec4(ImGuiCol_Text), 15);
        if (custom) Hint(Utf8(entry.file));
        ImGui::PopID();
    }
}

void PlaySession::Picker(SDL_Window* window) {
    ImGui::BeginDisabled(pending_.valid() || dialog_.valid());
    ImGui::SetNextItemWidth(std::min(320.0f, ImGui::GetWindowWidth() - 730));
    if (ImGui::BeginCombo("##roster", player_ ? current_.name.c_str() : "Choose creature")) {
        if (ImGui::IsWindowAppearing()) Refresh();
        Choose(true);
        Choose(false);
        if (roster_.empty()) Label("Open a local creature first.");
        ImGui::EndCombo();
    }
    ButtonLine();
    if (ImGui::Button("Load creature", {129, 32})) dialog_ = Dialog::Open(window, creatureFiles);
    Hint("Try a .bwcreature, .glb or .fbx file without installing it.");
    ImGui::EndDisabled();
}

bool PlaySession::Header(SDL_Window* window) {
    Icon();
    ImGui::SameLine(55);
    ImGui::SetCursorPosY(16);
    Label("Play", 20, mint);
    ButtonLine();
    Picker(window);
    ButtonLine();
    ImGui::BeginDisabled(!player_);
    if (ImGui::Button("Action", {85, 32})) {
        elapsed_ = 0;
        action_ = Action::Special;
    }
    Hint("Trigger the creature's action  ·  Space");
    ButtonLine();
    if (ImGui::Button("Reset view", {105, 32})) travel_.Centre();
    Hint("Return to the chase camera  ·  R");
    ButtonLine();
    ImGui::BeginDisabled(map_.towns.empty());
    if (ImGui::Button("Next town", {105, 32})) Teleport(map_.towns[town_++ % map_.towns.size()]);
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    ImGui::SameLine(ImGui::GetWindowWidth() - 126);
    ImGui::SetCursorPosY(12);
    const bool exit = ImGui::Button("Exit play", {110, 32});
    Hint("Return to the map editor  ·  Esc");
    return exit || (!Popup() && !dialog_.valid() && ImGui::IsKeyPressed(ImGuiKey_Escape, false));
}

void PlaySession::Update(bool active) {
    const auto& io = ImGui::GetIO();
    const float dt = std::min(io.DeltaTime, 0.1f);
    elapsed_ += dt;
    if (!active || io.WantTextInput || io.KeyCtrl || io.KeyAlt || io.KeySuper) return;
    if (ImGui::IsKeyPressed(ImGuiKey_R, false)) travel_.Centre();
    if (ImGui::Shortcut(ImGuiKey_Space, ImGuiInputFlags_RouteGlobal | ImGuiInputFlags_RouteOverFocused)) {
        action_ = Action::Special;
        elapsed_ = 0;
    }
    if (action_ == Action::Special && elapsed_ < player_->Duration(Action::Special)) return;
    const float forward = Down(ImGuiKey_W, ImGuiKey_UpArrow) - Down(ImGuiKey_S, ImGuiKey_DownArrow);
    const float turn = Down(ImGuiKey_D, ImGuiKey_RightArrow) - Down(ImGuiKey_A, ImGuiKey_LeftArrow);
    const bool moving = travel_.Move(forward, turn, io.KeyShift, dt);
    const auto next = moving ? (io.KeyShift ? Action::Run : Action::Walk) : Action::Idle;
    if (action_ != next) elapsed_ = 0;
    action_ = next;
}

void PlaySession::Teleport(Point point) {
    status_ = travel_.Spawn(point) ? "" : "No accessible land nearby. Click a different point on the minimap.";
}

void PlaySession::Compass(const Canvas& canvas, ImVec2 pos, float size) {
    const auto end = ImVec2(pos.x + size, pos.y + size);
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddImageRounded(reinterpret_cast<ImTextureID>(canvas.OverviewTexture(map_)), pos, end, {1, 0}, {0, 1}, IM_COL32_WHITE, 7);
    draw->AddRect(pos, end, IM_COL32(214, 230, 243, 192), 7);
    const auto project = [&](Point p) { return ImVec2(end.x - p.x * size / edge, pos.y + p.z * size / edge); };
    for (const auto& town : map_.towns) draw->AddCircleFilled(project(town), 2, IM_COL32(255, 210, 100, 255));
    const auto pose = travel_.Transform();
    const auto at = project(pose.origin);
    const ImVec2 tip{at.x + pose.sine * 12, at.y + pose.cosine * 12};
    draw->AddLine(at, tip, IM_COL32_BLACK, 6);
    draw->AddLine(at, tip, IM_COL32_WHITE, 3);
    draw->AddCircleFilled(at, 6, IM_COL32_BLACK);
    draw->AddCircleFilled(at, 4, ImGui::ColorConvertFloat4ToU32(mint));
    if (!ImGui::IsItemHovered() || !ImGui::IsMouseHoveringRect(pos, end)) return;
    ImGui::SetTooltip("Click to travel here");
    if (ImGui::IsMouseClicked(0)) {
        const auto mouse = ImGui::GetMousePos();
        Teleport({(end.x - mouse.x) * edge / size, 0, (mouse.y - pos.y) * edge / size});
    }
}

RenderLayer PlaySession::Prepare(SDL_GPUCommandBuffer* commands) {
    player_->Pose(action_, elapsed_);
    auto& scene = player_->Model();
    scene.instances.at(0) = travel_.Transform();
    if (upload_) {
        actor_.Upload(commands, scene);
        upload_ = false;
    } else {
        actor_.UpdateVertices(commands, scene);
        actor_.UpdateInstances(commands, scene);
    }
    ViewOptions options;
    options.floor = false;
    options.alignment = player_->Alignment();
    return {actor_, scene, selection_, options};
}

void PlaySession::Viewport(Canvas& canvas, SDL_GPUCommandBuffer* commands) {
    const auto pos = ImGui::GetCursorScreenPos(), size = ImGui::GetContentRegionAvail();
    if (size.x < 1 || size.y < 1) return;
    if (!player_) {
        ImGui::SetCursorPos({size.x / 2 - 180, size.y / 2});
        Label(pending_.valid() ? "Loading creature..." : "Load a .bwcreature, .glb or .fbx to play.", 19, mint);
        return;
    }
    const auto& io = ImGui::GetIO();
    ImGui::InvisibleButton("Island", size);
    const bool drag = ImGui::IsItemActive() && ImGui::IsMouseDragging(0);
    travel_.Orbit(drag ? io.MouseDelta.x : 0, drag ? io.MouseDelta.y : 0, ImGui::IsItemHovered() ? io.MouseWheel : 0);
    Update(!Popup() && !dialog_.valid() && !pending_.valid());
    const auto width = static_cast<unsigned>(size.x * io.DisplayFramebufferScale.x);
    const auto height = static_cast<unsigned>(size.y * io.DisplayFramebufferScale.y);
    const auto view = travel_.Chase(player_->Height(), size.x / size.y);
    const auto layer = Prepare(commands);
    auto* surface = canvas.Play(map_, commands, view, &layer, width, height);
    ImGui::GetWindowDrawList()->AddImage(reinterpret_cast<ImTextureID>(surface), pos, {pos.x + size.x, pos.y + size.y});
    const auto side = std::clamp(size.y * 0.23f, 120.0f, 200.0f);
    Compass(canvas, {pos.x + size.x - side - 16, pos.y + 16}, side);
}

bool PlaySession::Draw(const Frame& frame, Canvas& canvas) {
    Poll(frame.open);
    const auto [width, height] = EditorSize();
    Pane("Play controls", 0, 0, width, header, {16, 14});
    const bool exit = Header(frame.window);
    ImGui::End();
    if (exit) return false;
    Pane("Play view", 0, header + 1, width, height - footer - header - 2, {0, 0});
    try {
        Viewport(canvas, frame.commands);
    } catch (const std::exception& error) {
        status_ = error.what();
        player_.reset();
    }
    ImGui::End();
    Pane("Play status", 0, height - footer, width, footer, {15, 10});
    if (!status_.empty()) {
        Label(status_.c_str(), 14, pending_.valid() ? mint : warning);
        Hint(status_);
    } else {
        Label("W/S  ·  Move     A/D  ·  Turn     Shift  ·  Run     Space  ·  Action     "
              "Drag  ·  Orbit     Scroll  ·  Zoom     Click minimap  ·  Travel");
        ImGui::SameLine(width - 142);
        const auto p = travel_.Position();
        ImGui::TextColored(mint, "X %.0f   Z %.0f", p.x, p.z);
    }
    ImGui::End();
    return true;
}
}  // namespace studio::land
