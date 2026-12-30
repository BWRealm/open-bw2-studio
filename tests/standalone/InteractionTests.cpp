#include "Editor.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
void Check(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}

ImGuiWindow* Window(std::string_view prefix) {
    for (auto* w : ImGui::GetCurrentContext()->Windows)
        if (std::string_view(w->Name).starts_with(prefix)) return w;
    throw std::runtime_error("child window missing");
}

void Press(SDL_Keycode key, source_editor::Editor& editor) {
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = key;
#ifdef __APPLE__
    event.key.mod = SDL_KMOD_GUI;
#else
    event.key.mod = SDL_KMOD_CTRL;
#endif
    editor.Handle(event);
}

// Drive the real editor through ImGui events without a video device or window.
void Exercise() {
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.DisplaySize = {1150, 760};
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    unsigned char* pixels;
    int width, height;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);

    source_editor::Editor editor(nullptr, nullptr);
    auto tick = [&editor](int count = 1) {
        while (count--) {
            ImGui::NewFrame();
            Check(editor.Draw(), "unexpected editor close");
            ImGui::Render();
        }
    };
    tick(3);
    Check(editor.Editing(), "initial focus");
    bool highlight = false;
    for (const auto* list : ImGui::GetDrawData()->CmdLists)
        for (const auto& vertex : list->VtxBuffer)
            if (vertex.col == IM_COL32(122, 215, 255, 255)) highlight = true;
    Check(highlight, "keyword decoration reaches the draw list");
    const auto& input = ImGui::GetCurrentContext()->InputTextState;
    auto text = [&] { return std::string_view(input.TextA.Data, static_cast<std::size_t>(input.TextLen)); };
    Check(text().starts_with("begin script"), "template visible");
    Press(SDLK_F, editor);
    tick(2);
    io.AddInputCharactersUTF8("FirstLight");
    tick(2);
    Press(SDLK_F3, editor);
    tick(3);
    Check(editor.Editing() && input.HasSelection() && input.GetSelectionStart() == 13 && input.GetSelectionEnd() == 23,
          "search selects the first declaration");
    ImGui::ActivateItemByID(Window("Studio/Tools_")->GetID("Insert"));
    tick(3);
    Check(text().starts_with("begin script [0, 0, 0]\n"), "coordinate replaces just the selected range");
    SDL_Event quit{};
    quit.type = SDL_EVENT_QUIT;
    editor.Handle(quit);
    tick(2);
    Check(!ImGui::GetCurrentContext()->OpenPopupStack.empty(), "dirty close requires confirmation");
    ImGui::ActivateItemByID(Window("Unsaved changes")->GetID("Cancel"));
    tick(2);
    Check(ImGui::GetCurrentContext()->OpenPopupStack.empty(), "cancel keeps the document open");
    Press(SDLK_N, editor);
    tick(2);
    ImGui::ActivateItemByID(Window("Unsaved changes")->GetID("Discard"));
    tick(4);
    Check(editor.Editing() && text().starts_with("begin script FirstLight"), "discard resets to clean template");
    editor.Handle(quit);
    ImGui::NewFrame();
    Check(!editor.Draw(), "clean close finishes immediately");
    ImGui::Render();
}
}  // namespace

int main() {
    ImGui::CreateContext();
    try {
        Exercise();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        ImGui::DestroyContext();
        return 1;
    }
    ImGui::DestroyContext();
}
