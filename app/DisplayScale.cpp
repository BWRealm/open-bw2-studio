#include "DisplayScale.h"

#include <SDL3/SDL.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>

namespace studio {
namespace {
constexpr std::array choices{100, 125, 150, 175, 200, 225, 250, 300};

std::filesystem::path Preference() {
    std::unique_ptr<char, decltype(&SDL_free)> folder(SDL_GetPrefPath("BWRealm", "OpenBW2Studio"), SDL_free);
    if (!folder) return {};
    const std::string_view text(folder.get());
    return std::filesystem::path(std::u8string(text.begin(), text.end())) / "ui-scale.txt";
}

// SDL can submit a pointer fallback in NewFrame as well as motion events. Convert both before
// ImGui consumes them, then restore any events deferred by input trickling for the next frame.
void PointerUnits(ImGuiContext& context, float factor) {
    if (factor == 1) return;
    auto& mouse = context.IO.MousePos;
    if (ImGui::IsMousePosValid(&mouse)) {
        mouse.x *= factor;
        mouse.y *= factor;
    }
    for (auto& event : context.InputEventsQueue) {
        if (event.Type != ImGuiInputEventType_MousePos) continue;
        const ImVec2 point{event.MousePos.PosX, event.MousePos.PosY};
        if (!ImGui::IsMousePosValid(&point)) continue;
        event.MousePos.PosX *= factor;
        event.MousePos.PosY *= factor;
    }
}
}  // namespace

float DisplayScale::System(float display, float density) {
    if (!std::isfinite(display) || !std::isfinite(density) || density <= 0) return 1;
    return std::clamp(display / density, 1.f, 8.f);
}

DisplayScale::DisplayScale(SDL_Window* window, bool desktop) : window_(window), desktop_(desktop) {
    if (window && desktop) {
        int saved{};
        std::ifstream input(Preference());
        if ((input >> saved) && (input >> std::ws).eof()) SetPercent(saved);
    }
    UpdateWindow();
    auto& platform = ImGui::GetPlatformIO();
    if (platform.Platform_SetImeDataFn && !platform.Platform_ImeUserData) {
        ime_ = platform.Platform_SetImeDataFn;
        platform.Platform_ImeUserData = this;
        platform.Platform_SetImeDataFn = [](ImGuiContext* ctx, ImGuiViewport* viewport, ImGuiPlatformImeData* data) {
            auto& self = *static_cast<DisplayScale*>(ctx->PlatformIO.Platform_ImeUserData);
            auto converted = *data;
            converted.InputPos.x *= self.applied_;
            converted.InputPos.y *= self.applied_;
            converted.InputLineHeight *= self.applied_;
            self.ime_(ctx, viewport, &converted);
        };
    }
    ImGuiContextHook hook;
    hook.UserData = this;
    hook.Type = ImGuiContextHookType_NewFramePre;
    hook.Callback = [](ImGuiContext* ctx, ImGuiContextHook* h) { static_cast<DisplayScale*>(h->UserData)->Begin(*ctx); };
    begin_ = ImGui::AddContextHook(ImGui::GetCurrentContext(), &hook);
    hook.Type = ImGuiContextHookType_EndFramePost;
    hook.Callback = [](ImGuiContext* ctx, ImGuiContextHook* h) { static_cast<DisplayScale*>(h->UserData)->End(*ctx); };
    end_ = ImGui::AddContextHook(ImGui::GetCurrentContext(), &hook);
}

DisplayScale::~DisplayScale() {
    ImGui::RemoveContextHook(ImGui::GetCurrentContext(), begin_);
    ImGui::RemoveContextHook(ImGui::GetCurrentContext(), end_);
    if (ime_) {
        auto& platform = ImGui::GetPlatformIO();
        platform.Platform_SetImeDataFn = ime_;
        platform.Platform_ImeUserData = nullptr;
    }
}

void DisplayScale::SetPercent(int percent) {
    percent_ = std::ranges::find(choices, percent) == choices.end() ? 0 : percent;
}

void DisplayScale::UpdateWindow() {
    const float automatic = window_ ? System(SDL_GetWindowDisplayScale(window_), SDL_GetWindowPixelDensity(window_)) : 1.f;
    const float target = percent_ ? percent_ / 100.f : automatic;
    const auto monitor = window_ ? SDL_GetDisplayForWindow(window_) : 0;
    if (target == requested_ && monitor_ == monitor) return;
    const bool initial = requested_ == 0;
    requested_ = target;
    monitor_ = monitor;
    SDL_Rect bounds;
    if (!window_ || !SDL_GetDisplayUsableBounds(monitor, &bounds)) return;
    const int w = std::max(1, bounds.w - 44), h = std::max(1, bounds.h - 78);
    SDL_SetWindowMinimumSize(window_, std::min(w, int(std::ceil((desktop_ ? 920 : 720) * target))),
                             std::min(h, int(std::ceil((desktop_ ? 650 : 440) * target))));
    if (initial && target > 1 && !(SDL_GetWindowFlags(window_) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN))) {
        const int width = std::min(w, int((desktop_ ? 1440 : 1150) * target));
        const int height = std::min(h, int((desktop_ ? 898 : 760) * target));
        SDL_SetWindowSize(window_, width, height);
        SDL_SetWindowPosition(window_, bounds.x + (bounds.w - width) / 2, bounds.y + (bounds.h - height) / 2);
    }
}

void DisplayScale::Begin(ImGuiContext& context) {
    UpdateWindow();
    auto& io = context.IO;
    const float fit = std::min(io.DisplaySize.x / (desktop_ ? 920 : 720), io.DisplaySize.y / (desktop_ ? 650 : 440));
    applied_ = std::clamp(requested_, 1.f, std::max(1.f, fit));
    io.DisplaySize.x /= applied_;
    io.DisplaySize.y /= applied_;
    io.DisplayFramebufferScale.x *= applied_;
    io.DisplayFramebufferScale.y *= applied_;
    PointerUnits(context, 1.f / applied_);
}

void DisplayScale::End(ImGuiContext& context) {
    PointerUnits(context, applied_);
}

void DisplayScale::Menu(bool blocked) {
    ImGui::BeginDisabled(blocked);
    if (ImGui::Button("UI scale", {80, 32})) ImGui::OpenPopup("Display scale");
    ImGui::EndDisabled();
    if (!ImGui::BeginPopup("Display scale")) return;
    ImGui::TextDisabled("Interface size");
    const auto select = [&](const char* label, int value) {
        if (ImGui::MenuItem(label, nullptr, percent_ == value)) {
            SetPercent(value);
            if (window_ && !(std::ofstream(Preference()) << percent_ << '\n')) SDL_Log("Cannot save the interface scale.");
        }
    };
    select("System default", 0);
    for (const auto value : choices) select((std::to_string(value) + "%").c_str(), value);
    if (applied_ + 0.01f < requested_) ImGui::TextDisabled("Limited to fit this window");
    ImGui::EndPopup();
}
}  // namespace studio
