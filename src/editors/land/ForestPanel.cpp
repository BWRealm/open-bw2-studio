#include "MapEditor.h"
#include "rendering/Widgets.h"

#include <algorithm>

namespace studio::land {
void MapEditor::ForestChoice() {
    const auto label = forest_.forest ? "Forest " + std::to_string(*forest_.forest) : "New forest";
    ImGui::SetNextItemWidth(-1);
    if (!ImGui::BeginCombo("##forest", label.c_str())) return;
    if (ImGui::Selectable("New forest", !forest_.forest)) forest_.forest.reset();
    for (auto id : forests_) {
        if (ImGui::Selectable(("Forest " + std::to_string(id)).c_str(), forest_.forest == id)) forest_.forest = id;
    }
    ImGui::EndCombo();
}

void MapEditor::ForestSpecies() {
    auto& mix = forest_.species;
    ImGui::TextColored(mint, "SPECIES   /   %zu selected", mix.size());
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##treeFilter", "Filter trees...", speciesSearch_, sizeof(speciesSearch_), ImGuiInputTextFlags_EscapeClearsAll);
    const auto filter = Key(speciesSearch_);
    ImGui::BeginChild("Species", {0, 125}, ImGuiChildFlags_Borders);
    for (const auto& type : palette_) {
        if (type.layer != Layer::Trees || Key(type.label).find(filter) == std::string::npos) continue;
        const auto it = std::ranges::find(mix, type.label, &PlacementType::label);
        bool selected = it != mix.end();
        if (!ImGui::Checkbox(type.label.c_str(), &selected)) continue;
        if (selected) mix.push_back(type);
        else mix.erase(it);
        planting_ = !mix.empty();
    }
    ImGui::EndChild();
}

void MapEditor::ForestSettings() {
    constexpr auto clamp = ImGuiSliderFlags_AlwaysClamp;
    ImGui::PushItemWidth(-1);
    ImGui::SliderInt("##trees", &forest_.count, 1, ForestBrush::limit, "Tree count   %d", clamp | ImGuiSliderFlags_Logarithmic);
    Hint("Target per click. The preview shows how many trees fit.");
    ImGui::BeginDisabled(forest_.count == 1);
    ImGui::SliderFloat("##range", &forest_.radius, ForestBrush::minRadius, ForestBrush::maxRadius, "Radius   %.1f m", clamp);
    auto density = forest_.Density();
    if (ImGui::DragFloat("##density", &density, 1.f, 0.1f, 10000.f, "Density   %.1f / ha", clamp)) forest_.SetDensity(density);
    Hint("Requested trees per hectare. Increase density to shrink the radius while keeping the count.");
    ImGui::EndDisabled();
    ImGui::SliderFloat("##gap", &forest_.spacing, 1, 40, "Min. gap   %.1f m", clamp);
    Hint("Minimum distance between trunks, including existing trees.");
    ImGui::DragFloatRange2("##scale", &forest_.small, &forest_.large, .01f, .1f, 4.f, "Min %.2fx", "Max %.2fx", clamp);
    Hint("Choose a random scale range for each tree.");
    ImGui::PopItemWidth();
    ImGui::Checkbox("Dry land only", &forest_.dry);
    ImGui::Checkbox("Avoid roads and objects", &forest_.avoid);
    Hint("Keep clear of path lines and object centres. Large buildings and curved roads can still overlap the brush.");
    ImGui::Checkbox("Scenic", &forest_.scenic);
    Hint("Set the scenic flag on every tree in the group.");
}

void MapEditor::ForestPanel() {
    if (ImGui::Button(BackLabel(), {-1, 0})) return ChooseTool(Tool::Library);
    if (!PaletteReady()) return;
    Label("FORESTS", 15, mint);
    ForestChoice();
    Hint("Create a numbered group or add to an existing BWE forest. A new group is selected after planting.");
    ForestSpecies();
    ForestSettings();
    canvas_.GridControl();
    ImGui::Checkbox("Repeat placement", &repeatForest_);
    ImGui::BeginDisabled(forest_.species.empty() || Busy());
    if (Choice(planting_ ? "Cancel" : "Plant trees", planting_, 108)) planting_ = !planting_;
    ImGui::SameLine();
    if (ImGui::Button("Shuffle", {-1, 0})) {
        ++forest_.seed;
        planting_ = true;
    }
    ImGui::BeginDisabled(!canvas_.pin);
    if (ImGui::Button("Plant at pin", {-1, 0})) Plant(canvas_.Snap(doc_->map, *canvas_.pin));
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    if (forest_.species.empty()) ImGui::TextWrapped("Select one or more tree species above.");
    else if (planting_) ImGui::TextWrapped("Hover to preview. Click to plant, Shift + click to pin. Esc cancels.");
    else ImGui::TextWrapped("Select individual trees to edit them. Use Plant trees to place another group.");
}

void MapEditor::Plant(Point centre) {
    try {
        const auto& catalog = *doc_->catalog;
        const auto& entry = catalog.maps.at(doc_->index);
        auto plan = PlanForest(doc_->map, catalog, entry, forest_, centre);
        const auto group = plan.forest;
        const auto count = plan.items.size();
        placements_.Plant(doc_->map, catalog, entry, std::move(plan));
        forest_.forest = group;
        ++forest_.seed;
        planting_ = repeatForest_;
        canvas_.visible[Index(Layer::Trees)] = true;
        ObjectsChanged(-1);
        if (count < static_cast<std::size_t>(forest_.count))
            status_ = "Planted " + std::to_string(count) + " of " + std::to_string(forest_.count) + " trees. Increase radius or reduce the gap.";
    } catch (const std::exception& error) {
        status_ = error.what();
    }
}
}  // namespace studio::land
