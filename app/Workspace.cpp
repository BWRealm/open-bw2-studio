#include "Workspace.h"
#include "DisplayScale.h"

#include <cstdint>

#include "editors/creature/Editor.h"
#include "editors/land/MapEditor.h"
#include "editors/model/Editor.h"
#include "rendering/Widgets.h"

#include <array>
#include <filesystem>
#include <memory>
#include <utility>

namespace studio {
namespace {
constexpr float barHeight = 46;
constexpr std::array names{"Land", "Challenge", "Models", "Creatures"};
constexpr std::array keys{ImGuiKey_1, ImGuiKey_2, ImGuiKey_3, ImGuiKey_4};

Area Destination(const std::string& path, Area current) {
    const auto ext = Key(Utf8(Path(path).extension()));
    if (ext == ".challenge") return Area::Challenge;
    if (ext == ".bwe" || ext == ".ter") return current == Area::Challenge ? current : Area::Map;
    if (ext == ".bwm" || ext == ".obj") return Area::Model;
    if (ext == ".csk" || ext == ".bwcreature" || ext == ".glb" || ext == ".fbx") return Area::Creature;
    return current;
}

bool Folder(const std::string& path) {
    std::error_code ec;
    return !path.empty() && std::filesystem::is_directory(Path(path), ec);
}

class Workspace {
public:
    Workspace(SDL_GPUDevice* device, Area area, const std::string& path)
        : area_(Destination(path, area)), root_(Folder(path) ? path : DefaultSource()), map_(device, "", area_ == Area::Challenge) {
        Open(device, path);
    }

    Area Draw(const Frame& frame) {
        Frame current = frame;
        if (!current.open.empty() && !map_.Playing()) {
            if (Folder(current.open)) root_ = current.open;
            const auto target = Destination(current.open, area_);
            if (target != area_) Switch(frame.device, target, current.open);
        }
        Navigation(current);
        current.closing = false;
        if (area_ == Area::Model) model_->Draw(current);
        else if (area_ == Area::Creature) creature_->Draw(current);
        else {
            map_.Draw(current);
            area_ = map_.ChallengeVisible() ? Area::Challenge : Area::Map;
        }
        PaneArea("", 0);
        if (frame.closing && !Close(frame.window)) frame.cancelClose = true;
        return area_;
    }

private:
    // The SDL3 platform backend stores a window ID in the main viewport.
    DisplayScale scale_{SDL_GetWindowFromID(static_cast<SDL_WindowID>(reinterpret_cast<std::uintptr_t>(ImGui::GetMainViewport()->PlatformHandle))), true};
    Area area_;
    std::string root_;
    land::MapEditor map_;
    bool visitedMap_{};
    std::unique_ptr<Editor> model_;
    std::unique_ptr<creature::Editor> creature_;

    void Open(SDL_GPUDevice* device, const std::string& source) {
        if (area_ == Area::Model) model_ = std::make_unique<Editor>(device, source);
        else if (area_ == Area::Creature) creature_ = std::make_unique<creature::Editor>(device, source);
        else {
            map_.OpenSource(source);
            visitedMap_ = true;
        }
    }

    void Switch(SDL_GPUDevice* device, Area target, std::string& incoming) {
        if (target != Area::Challenge) map_.StopPreview();
        area_ = target;
        const bool map = target == Area::Map || target == Area::Challenge;
        if (map) map_.ShowChallenge(target == Area::Challenge);
        if ((map && !visitedMap_) || (target == Area::Model && !model_) || (target == Area::Creature && !creature_)) {
            Open(device, incoming.empty() ? root_ : std::exchange(incoming, {}));
        }
    }

    bool Close(SDL_Window* window) {
        if (!map_.ConfirmClose(window)) {
            area_ = map_.ChallengeVisible() ? Area::Challenge : Area::Map;
            return false;
        }
        if (model_ && model_->Dirty() && !land::ScriptPane::Discard(window, "Discard unsaved model changes?")) {
            area_ = Area::Model;
            return false;
        }
        if (creature_ && creature_->Dirty() && !land::ScriptPane::Discard(window, "Discard unsaved creature changes?")) {
            area_ = Area::Creature;
            return false;
        }
        return true;
    }

    void Navigation(Frame& frame) {
        const float width = ImGui::GetIO().DisplaySize.x;
        const bool dirty[] = {map_.HasMapChanges(), map_.HasScriptChanges(), model_ && model_->Dirty(), creature_ && creature_->Dirty()};
        const bool blocked = ChoosingSource() || map_.Playing() || !frame.open.empty() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, {0.047f, 0.054f, 0.069f, 1});
        Pane("Studio navigation", 0, 0, width, barHeight, {16, 9});
        ImGui::PopStyleColor();
        Icon();
        ImGui::SameLine(56);
        ImGui::SetCursorPosY(12);
        Label("Open BW2 Studio", 18, {0.94f, 0.96f, 0.97f, 1});
        ImGui::BeginDisabled(blocked);
        for (std::size_t i = 0; i < names.size(); ++i) {
            const Area target = static_cast<Area>(i);
            const bool activeTab = area_ == target;
            ImGui::SetCursorPos({232 + 113.f * i, 7});
            const auto label = std::string(names[i]) + (dirty[i] ? " *" : "") + "###tab" + std::to_string(i);
            ImGui::PushStyleColor(ImGuiCol_Button, activeTab ? active : ImVec4{0, 0, 0, 0});
            ImGui::PushStyleColor(ImGuiCol_Text, activeTab ? mint : ImVec4{0.74f, 0.77f, 0.82f, 1});
            const bool pressed = ImGui::Button(label.c_str(), {107, 32});
            ImGui::PopStyleColor(2);
            if (activeTab) ImGui::GetWindowDrawList()->AddRectFilled({238 + 113.f * i, 44}, {333 + 113.f * i, 46}, ImGui::GetColorU32(mint));
            Hint("Switch workspace  ·  Ctrl / Cmd + " + std::to_string(i + 1));
            if (!blocked && (pressed || ImGui::Shortcut(ImGuiMod_Shortcut | keys[i], ImGuiInputFlags_RouteGlobal))) {
                Switch(frame.device, target, frame.open);
            }
        }
        ImGui::EndDisabled();
        ImGui::SetCursorPos({width - 234, 7});
        scale_.Menu(blocked);
        ImGui::BeginDisabled(blocked);
        ImGui::SetCursorPos({width - 146, 7});
        if (ImGui::Button("Game folder ...", {130, 32})) ImGui::OpenPopup("Workspace files");
        Hint(root_.empty() ? "Choose a shared folder for the editors" : root_);
        ImGui::EndDisabled();
        if (ImGui::BeginPopup("Workspace files")) {
            ImGui::TextDisabled("SHARED SOURCE");
            if (!root_.empty()) {
                ImGui::PushTextWrapPos(390);
                ImGui::TextUnformatted(root_.c_str());
                ImGui::PopTextWrapPos();
                if (ImGui::MenuItem("Load in this workspace")) frame.open = root_;
            }
            if (ImGui::MenuItem("Choose game folder...")) ChooseSource(frame.window, nullptr, 0);
            ImGui::TextDisabled("New workspaces use this folder. Open edits stay in place.");
            ImGui::EndPopup();
        }
        ImGui::End();
        PaneArea(names[static_cast<int>(area_)], barHeight + 1);
    }
};
}  // namespace

WorkspacePanel MakeWorkspace(SDL_GPUDevice* device, Area area, const std::string& path) {
    auto workspace = std::make_shared<Workspace>(device, area, path);
    return [workspace](const Frame& frame) { return workspace->Draw(frame); };
}

int OpenStudio(Area area, const std::string& path) {
    return RunDesktop("Open BW2 Studio", [&](SDL_GPUDevice* device) {
        return MakeWorkspace(device, area, path);
    });
}
}  // namespace studio
