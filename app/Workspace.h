#pragma once
#include "rendering/Desktop.h"

namespace studio {
enum class Area { Map, Challenge, Model, Creature };
using WorkspacePanel = std::function<Area(const Frame&)>;
WorkspacePanel MakeWorkspace(SDL_GPUDevice* device, Area area, const std::string& path);
int OpenStudio(Area area, const std::string& path);
}
