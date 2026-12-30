#pragma once

#include "land/WallEdit.h"
#include "rendering/Renderer.h"

namespace studio::land {
// A separate depth-tested layer for uncommitted placements. Cache just the wall meshes,
// then stream transforms without re-uploading the map or changing exported commands.
class WallGhost {
public:
    void Begin();
    void Building(const Land& map, const std::string& label, Point at, float angle);
    void Span(const Land& map, unsigned town, std::span<const Point> line);
    void Finish(SDL_GPUDevice* device);
    bool Visible() const { return visible_; }
    bool Changed() const { return visible_ && (transforms_ || upload_); }
    void Clear() { visible_ = false; }
    std::optional<RenderLayer> Render(SDL_GPUCommandBuffer* commands, ViewOptions options);

private:
    struct Mesh {
        std::size_t part{};
        std::vector<Instance> instances;
    };
    std::map<std::string, Mesh> meshes_;
    Scene scene_;
    Selection selection_;
    std::unique_ptr<Renderer> renderer_;
    bool upload_{}, visible_{}, transforms_{};
    void Add(const Land& map, const std::string& key, Instance pose);
    std::size_t Cache(const Land& map, const WallModel& model);
};
}  // namespace studio::land
