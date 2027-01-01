#pragma once

#include <imgui.h>

struct SDL_Window;

namespace studio {
// The SDL backend supplies window coordinates. Keep all editor layout and picking in logical units.
class DisplayScale {
public:
    explicit DisplayScale(SDL_Window* window, bool desktop);
    ~DisplayScale();
    DisplayScale(const DisplayScale&) = delete;
    DisplayScale& operator=(const DisplayScale&) = delete;

    void Menu(bool blocked);
    static float System(float display, float density);
    void SetPercent(int percent);
    int Percent() const { return percent_; }

private:
    SDL_Window* window_;
    bool desktop_;
    int percent_{};
    float requested_{}, applied_{1};
    unsigned monitor_{};
    ImGuiID begin_{}, end_{};
    using Ime = void (*)(ImGuiContext*, ImGuiViewport*, ImGuiPlatformImeData*);
    Ime ime_{};

    void UpdateWindow();
    void Begin(ImGuiContext& context);
    void End(ImGuiContext& context);
};
}  // namespace studio
