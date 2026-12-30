#pragma once

#include "Canvas.h"
#include "Travel.h"
#include "creature/Player.h"
#include "rendering/Desktop.h"

#include <future>

namespace studio::land {
class PlaySession {
public:
    PlaySession(SDL_GPUDevice* device, const Library& library, const Land& map, Point start, std::optional<float> radius = {});
    bool Draw(const Frame& frame, Canvas& canvas);

private:
    const Library& library_;
    const Land& map_;
    Travel travel_;
    Renderer actor_;
    Selection selection_;
    std::vector<creature::ChoiceEntry> roster_;
    std::vector<creature::ChoiceEntry> local_;
    std::optional<creature::Player> player_;
    std::size_t town_{};
    creature::ChoiceEntry requested_, current_;
    std::future<creature::Player> pending_;
    std::future<std::string> dialog_;
    creature::Action action_{};
    float elapsed_{};
    bool upload_{};
    std::string status_;

    void Select(const creature::ChoiceEntry& entry);
    void Accept(creature::Player player);
    void Poll(std::string file);
    void Refresh();
    void Choose(bool custom);
    void Picker(SDL_Window* window);
    bool Header(SDL_Window* window);
    void Update(bool active);
    void Teleport(Point point);
    void Compass(const Canvas& canvas, ImVec2 pos, float size);
    void Viewport(Canvas& canvas, SDL_GPUCommandBuffer* commands);
    RenderLayer Prepare(SDL_GPUCommandBuffer* commands);
};
}  // namespace studio::land
