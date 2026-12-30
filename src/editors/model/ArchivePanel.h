#pragma once

#include "assets/Library.h"

#include <future>
#include <optional>

struct SDL_Window;

namespace studio {
class ArchivePanel {
public:
    void Draw(SDL_Window* window, const Asset* model, const std::string& output = {});

private:
    enum class Pick { Folder, Model, Destination };
    std::optional<Asset> model_;
    std::string folder_, replacement_, status_;
    std::future<std::string> dialog_, save_;
    Pick picking_{};
    bool fromFolder_{}, failed_{};

    void Poll();
    void Source(SDL_Window* window);
    void Model(SDL_Window* window);
    void Actions(SDL_Window* window);
    void Write(const std::string& destination);
};
}  // namespace studio
