#pragma once

#include "Source.h"

#include <SDL3/SDL.h>
#include <memory>
#include <mutex>

namespace source_editor {
class Editor {
public:
    explicit Editor(SDL_Window* window, const char* path);
    void Handle(const SDL_Event& event);
    bool Draw();
    bool Editing() const { return editing_; }
private:
    enum class Command { None, New, Open, Quit };
    struct Dialog {
        std::mutex lock;
        bool saving{}, ready{};
        std::string path, error, suggestion;
    };
    struct Bookmark {
        std::string name;
        Point value;
    };

    SDL_Window* window_;
    Buffer doc_;
    LineIndex lines_;
    EditRequest edit_;
    std::shared_ptr<Dialog> dialog_;
    std::filesystem::path nextFile_, overwrite_;
    Command pending_{};
    bool quitting_{}, waiting_{}, editing_{}, focusFind_{}, focusEditor_{true};
    std::string status_, query_, label_;
    bool error_{};
    int revision_{};
    std::vector<std::size_t> found_;
    std::size_t match_{};
    Point coordinates_{};
    std::vector<Bookmark> bookmarks_;

    void Choose(bool save);
    void ReceiveDialog();
    void Request(Command command, std::filesystem::path path = {});
    void Continue();
    void SaveAs(const std::filesystem::path& path, bool replace = false);
    void Save();
    void Notice(std::string message, bool error = false);
    void Confirm();
    void Reindex();
    void Search(bool reverse);
    void Sidebar();
    void Coordinates();
    void TextArea();
    void StatusBar();
};
}  // namespace source_editor
