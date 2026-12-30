#include "CommandOutput.h"
#include "Editor.h"

#include <SDL3/SDL_main.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string_view>

namespace {
void Style(SDL_Window* window) {
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    // Load a locally installed monospace font if available. The embedded
    // ImGui font still works on machines with a different font selection.
#ifdef _WIN32
    const char* systemFont = "C:/Windows/Fonts/consola.ttf";
#elif defined(__APPLE__)
    const char* systemFont = "/System/Library/Fonts/Menlo.ttc";
#else
    const char* systemFont = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf";
#endif
    std::error_code error;
    if (std::filesystem::is_regular_file(systemFont, error)) io.Fonts->AddFontFromFileTTF(systemFont, 16);
    auto& style = ImGui::GetStyle();
    style.WindowRounding = 0;
    style.ChildRounding = 6;
    style.FrameRounding = 4;
    style.FramePadding = {9, 6};
    style.WindowPadding = {13, 12};
    style.ItemSpacing = {8, 9};
    style.ScrollbarSize = 11;
    style.Colors[ImGuiCol_WindowBg] = {0.08f, 0.11f, 0.15f, 1};
    style.Colors[ImGuiCol_ChildBg] = {0.09f, 0.12f, 0.16f, 1};
    style.Colors[ImGuiCol_FrameBg] = {0.14f, 0.19f, 0.25f, 1};
    style.Colors[ImGuiCol_Border] = {0.18f, 0.24f, 0.30f, 1};
    style.Colors[ImGuiCol_Button] = {0.15f, 0.26f, 0.32f, 1};
    style.Colors[ImGuiCol_ButtonHovered] = {0.12f, 0.42f, 0.44f, 1};
    style.Colors[ImGuiCol_ButtonActive] = {0.12f, 0.50f, 0.49f, 1};
    style.Colors[ImGuiCol_HeaderHovered] = {0.14f, 0.31f, 0.37f, 1};
    style.Colors[ImGuiCol_TextSelectedBg] = {0.13f, 0.48f, 0.52f, 0.72f};
    const float scale = std::max(1.0f, SDL_GetWindowDisplayScale(window) / std::max(1.0f, SDL_GetWindowPixelDensity(window)));
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
    style.FontSizeBase = 16;
}

int Run(SDL_Window* window, SDL_Renderer* renderer, const char* path) {
    source_editor::Editor editor(window, path);
    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            // ImGui's default escape action reverts all edits since focus.
            if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE && editor.Editing()) continue;
            ImGui_ImplSDL3_ProcessEvent(&event);
            editor.Handle(event);
        }
        if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) SDL_Delay(60);
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        running = editor.Draw();
        ImGui::Render();
        const auto density = ImGui::GetIO().DisplayFramebufferScale;
        SDL_SetRenderScale(renderer, density.x, density.y);
        SDL_SetRenderDrawColor(renderer, 20, 28, 38, 255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
        SDL_RenderPresent(renderer);
    }
    return 0;
}

int Desktop(const char* path) {
    using Window = std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)>;
    using Renderer = std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)>;
    Window window(SDL_CreateWindow("Open BW2 Studio   /   Challenge Source", 1150, 760,
                                    SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY), SDL_DestroyWindow);
    if (!window) return 1;
    SDL_SetWindowMinimumSize(window.get(), 720, 440);
    Renderer renderer(SDL_CreateRenderer(window.get(), nullptr), SDL_DestroyRenderer);
    if (!renderer) return 1;
    SDL_SetRenderVSync(renderer.get(), 1);
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    Style(window.get());
    int status = 1;
    if (ImGui_ImplSDL3_InitForSDLRenderer(window.get(), renderer.get())) {
        if (ImGui_ImplSDLRenderer3_Init(renderer.get())) {
            status = Run(window.get(), renderer.get(), path);
            ImGui_ImplSDLRenderer3_Shutdown();
        }
        ImGui_ImplSDL3_Shutdown();
    }
    ImGui::DestroyContext();
    return status;
}
}  // namespace

int main(int argc, char** argv) {
    const std::string_view first = argc > 1 ? argv[1] : "";
    if (first.starts_with("--") || first == "-h" || argc > 2) studio::AttachCommandOutput();
    if (first == "--self-test") {
        if (!source_editor::SelfTest()) return 1;
        std::puts("Open BW2 Studio source editor checks passed.");
        return 0;
    }
    if (first == "--help" || first == "-h" || argc > 2 || first.starts_with("--")) {
        std::puts("OpenBW2Studio [FILE.txt] | --self-test");
        return first == "--help" || first == "-h" ? 0 : 2;
    }
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "%s\n", SDL_GetError());
        return 1;
    }
    const int status = Desktop(argc > 1 ? argv[1] : nullptr);
    if (status) std::fprintf(stderr, "%s\n", SDL_GetError());
    SDL_Quit();
    return status;
}
