#include "StudioBridge.h"
#include "WallGhost.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <unordered_map>

namespace studio::land {
namespace {
bool EqualPose(const Instance& a, const Instance& b) {
    return a.origin.x == b.origin.x && a.origin.y == b.origin.y && a.origin.z == b.origin.z && a.scale == b.scale &&
           a.cosine == b.cosine && a.sine == b.sine;
}

void Gather(const Scene& source, const Part& part, Scene& scene, std::unordered_map<unsigned, unsigned>& copied) {
    for (std::size_t j = part.first; j < part.first + part.count; ++j) {
        const auto index = source.indices.at(j);
        auto [where, fresh] = copied.try_emplace(index, static_cast<unsigned>(scene.vertices.size()));
        if (fresh) scene.vertices.push_back(source.vertices.at(index));
        scene.indices.push_back(where->second);
    }
}
}  // namespace

void WallGhost::Begin() {
    visible_ = false;
    for (auto& [key, mesh] : meshes_) mesh.instances.clear();
}

std::size_t WallGhost::Cache(const Land& map, const WallModel& model) {
    if (scene_.materials.empty()) {
        scene_.levels = {1};
        scene_.materials.push_back({"Wall preview", Point(0.24f, 0.94f, 0.76f), DiffuseMap()});
        scene_.radius = map.scene.radius;
    }
    const auto first = static_cast<unsigned>(scene_.indices.size());
    std::unordered_map<unsigned, unsigned> copied;
    for (const auto& part : model.parts) {
        if (part.hidden || part.level > 1) continue;
        Gather(map.scene, part, scene_, copied);
    }
    const auto count = static_cast<unsigned>(scene_.indices.size()) - first;
    scene_.parts.push_back({model.mesh, 0, 0, first, count});
    upload_ = true;
    selection_.Reset(scene_);
    return scene_.parts.size() - 1;
}

void WallGhost::Add(const Land& map, const std::string& key, Instance pose) {
    const auto model = map.wallModels.find(key);
    if (model == map.wallModels.end() || model->second.parts.empty()) return;
    auto [where, fresh] = meshes_.try_emplace(key);
    if (fresh) where->second.part = Cache(map, model->second);
    where->second.instances.push_back(pose);
}

void WallGhost::Building(const Land& map, const std::string& label, Point at, float angle) {
    at.y = sdk::Elevation(map.terrain, at.x, at.z);
    Add(map, label, {at, 1, std::cos(angle), std::sin(angle)});
}

void WallGhost::Span(const Land& map, unsigned town, std::span<const Point> line) {
    std::vector<Placement> panels;
    if (!BuildWallSpan(map, town, line, panels)) return;
    for (const auto& item : panels) Add(map, item.label, item.RenderPose());
}

void WallGhost::Finish(SDL_GPUDevice* device) {
    if (!device || scene_.vertices.empty()) return;
    std::size_t slots = 1;
    for (const auto& [key, mesh] : meshes_) slots += mesh.instances.size();
    if (slots == 1) return;
    if (!renderer_) renderer_ = std::make_unique<Renderer>(device);
    if (slots > scene_.instances.size()) {
        scene_.instances.resize(std::bit_ceil(slots));
        upload_ = true;
    }
    std::size_t next = 1;
    for (const auto& [key, mesh] : meshes_) {
        auto& part = scene_.parts.at(mesh.part);
        const auto slot = scene_.instances.begin() + next;
        if (part.copies != mesh.instances.size() || !std::equal(mesh.instances.begin(), mesh.instances.end(), slot, EqualPose)) transforms_ = true;
        selection_.hidden[mesh.part] = mesh.instances.empty() || !part.count;
        part.firstInstance = static_cast<unsigned>(next);
        part.copies = static_cast<unsigned>(mesh.instances.size());
        std::copy(mesh.instances.begin(), mesh.instances.end(), slot);
        next += mesh.instances.size();
    }
    visible_ = true;
}

std::optional<RenderLayer> WallGhost::Render(SDL_GPUCommandBuffer* commands, ViewOptions options) {
    if (!visible_) return {};
    if (upload_) renderer_->Upload(commands, scene_);
    else if (transforms_) renderer_->UpdateInstances(commands, scene_);
    upload_ = transforms_ = false;
    options.grid = options.floor = options.textures = false;
    return RenderLayer{*renderer_, scene_, selection_, options};
}
}  // namespace studio::land
