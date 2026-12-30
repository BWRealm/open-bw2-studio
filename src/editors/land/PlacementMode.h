#pragma once

#include "land/Land.h"
#include "rendering/Widgets.h"

namespace studio::land {
// Scene selection lives on the canvas. Palette selection arms one placement unless explicitly repeated.
struct PlacementMode {
    int model{-1};
    Layer category{Layer::Count};
    bool repeat{};

    void Added() {
        if (!repeat) model = -1;
    }

    bool Options() {
        ImGui::Checkbox("Repeat placement", &repeat);
        Hint("Keep placing this model until you press Esc or Cancel.");
        const auto half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        const auto before = category;
        if (Choice("All", category == Layer::Count, half)) category = Layer::Count;
        ImGui::SameLine();
        if (Choice("Trees", category == Layer::Trees, -1)) category = Layer::Trees;
        if (Choice("Buildings", category == Layer::Buildings, half)) category = Layer::Buildings;
        ImGui::SameLine();
        if (Choice("Props", category == Layer::Props, -1)) category = Layer::Props;
        if (before == category) return false;
        model = -1;
        return true;
    }
};
}  // namespace studio::land
