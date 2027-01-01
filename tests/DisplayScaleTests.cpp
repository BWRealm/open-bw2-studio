#include "DisplayScale.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <cfloat>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace {
void Check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void Exercise() {
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    ImGui::GetStyle().FontSizeBase = 15;
    using studio::DisplayScale;
    static ImGuiPlatformImeData received;
    ImGui::GetPlatformIO().Platform_SetImeDataFn = [](ImGuiContext*, ImGuiViewport*, ImGuiPlatformImeData* data) { received = *data; };
    DisplayScale display(nullptr, true);
    Check(DisplayScale::System(2, 2) == 1 && DisplayScale::System(1.5f, 1) == 1.5f, "system density applied twice");
    Check(DisplayScale::System(2, 0) == 1 && DisplayScale::System(0, 1) == 1, "invalid SDL scale");
    display.SetPercent(999);
    Check(display.Percent() == 0, "invalid preference accepted");
    const auto frame = [&](float scale, float density = 1.f) {
        io.DisplaySize = {3840 / density, 2160 / density};
        io.DisplayFramebufferScale = {density, density};
        display.SetPercent(int(scale * 100 / density));
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({920, 650});
        ImGui::Begin("Navigation", nullptr, ImGuiWindowFlags_NoDecoration);
        ImGui::SetCursorPos({232, 7});
        ImGui::Button("Land", {107, 32});
        const bool hovered = ImGui::IsItemHovered();
        ImGui::End();
        ImGui::Render();
        const auto& draw = *ImGui::GetDrawData();
        Check(std::abs(draw.DisplaySize.x * scale - 3840) < .01f && std::abs(draw.DisplaySize.y * scale - 2160) < .01f, "4K menu geometry");
        Check(draw.FramebufferScale.x == scale && draw.FramebufferScale.y == scale, "framebuffer density");
        return hovered;
    };
    frame(2);
    io.AddMousePosEvent(500, 36);
    Check(frame(2), "menu hit test at 200%");
    ImGuiPlatformImeData ime;
    ime.InputPos = {92, 51};
    ime.InputLineHeight = 16;
    ImGui::GetPlatformIO().Platform_SetImeDataFn(ImGui::GetCurrentContext(), ImGui::GetMainViewport(), &ime);
    Check(received.InputPos.x == 184 && received.InputPos.y == 102 && received.InputLineHeight == 32 && ime.InputLineHeight == 16, "IME cursor position");
    frame(2, 2);
    io.AddMousePosEvent(375, 27);
    Check(frame(1.5f), "menu hit test at 150%");
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    Check(!frame(1.25f) && !ImGui::IsMousePosValid(), "mouse leave at 125%");
    frame(1);
    io.AddMousePosEvent(500, 36);
    io.AddMouseButtonEvent(0, true);
    io.AddMousePosEvent(700, 80);
    io.AddMouseButtonEvent(0, false);
    frame(2);
    Check(io.MousePosPrev.x == 250 && io.MousePosPrev.y == 18, "first click position");
    frame(2);
    Check(io.MousePosPrev.x == 350 && io.MousePosPrev.y == 40, "deferred drag scaled twice");
    frame(1.75f);
    frame(2.5f);
    frame(3);

    display.SetPercent(0);
    const auto menu = [&] {
        io.DisplaySize = {1440, 900};
        io.DisplayFramebufferScale = {1, 1};
        ImGui::NewFrame();
        ImGui::Begin("Navigation");
        const bool blocked = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
        display.Menu(blocked);
        ImGui::End();
        ImGui::Render();
    };
    menu();
    ImGui::ActivateItemByID(ImGui::FindWindowByName("Navigation")->GetID("UI scale"));
    menu();
    menu();
    auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
    Check(popups.Size == 1 && popups[0].Window, "scale menu did not open");
    ImGui::ActivateItemByID(popups[0].Window->GetID("150%"));
    menu();
    Check(display.Percent() == 150, "cannot select a scale while menu is open");
}
}  // namespace

int main() {
    ImGui::CreateContext();
    try {
        Exercise();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        ImGui::DestroyContext();
        return 1;
    }
    ImGui::DestroyContext();
}
