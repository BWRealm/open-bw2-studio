#include "StudioBridge.h"
#include "MapEditor.h"
#include "land/Tile.h"
#include "land/LayerEdit.h"
#include "assets/Dialog.h"
#include <cmath>
#include "rendering/Widgets.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <set>
#include <thread>

namespace studio::land {
namespace {
std::string Folder(const std::string& path) {
    const auto dir = path.substr(0, path.rfind('/'));
    return dir.substr(dir.rfind('/') + 1);
}

bool Swatch(const std::string& path, SDL_GPUTexture* texture, bool selected, ImVec2 size, const std::string& label = {}) {
    const auto origin = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_Button, selected ? active : ImVec4{0.12f, 0.15f, 0.19f, 1});
    const bool clicked = ImGui::Button("##tile", size);
    ImGui::PopStyleColor();
    const auto end = ImGui::GetItemRectMax();
    const float imageEnd = label.empty() ? end.y : end.y - 24;
    auto& draw = *ImGui::GetWindowDrawList();
    if (texture) draw.AddImage(reinterpret_cast<ImTextureID>(texture), {origin.x + 3, origin.y + 3}, {end.x - 3, imageEnd - 3});
    if (!label.empty()) RowText({origin.x + 5, imageEnd + 1}, size.x - 10, label, selected ? mint : ImGui::GetStyleColorVec4(ImGuiCol_Text), 13);
    if (selected || ImGui::IsItemHovered()) draw.AddRect(origin, end, ImGui::GetColorU32(mint), 4, 0, selected ? 2 : 1);
    Hint(path);
    return clicked;
}
}  // namespace

struct PatternShelf {
    SDL_GPUDevice* device;
    std::vector<std::shared_ptr<const Image>> shapes;
    std::vector<SDL_GPUTexture*> textures;
    PatternShelf(const Frame& frame, const Library& files, const std::string& terrain)
        : device(frame.device), shapes(BrushPatterns(files, terrain)) {
        for (const auto& shape : shapes) textures.push_back(UploadThumbnail(device, frame.commands, *shape));
    }
    ~PatternShelf() {
        for (auto* texture : textures) SDL_ReleaseGPUTexture(device, texture);
    }
    void Draw(Brush& brush) const {
        if (ImGui::Button("Round brush", {-1, 0})) {
            brush.pattern.reset();
            ImGui::CloseCurrentPopup();
        }
        if (shapes.empty()) ImGui::TextWrapped("Open a game installation with landscape/brushes01.tga to use patterns.");
        const auto width = (ImGui::GetContentRegionAvail().x - 7 * ImGui::GetStyle().ItemSpacing.x) / 8;
        for (std::size_t i = 0; i < shapes.size(); ++i) {
            if (i % 8) ImGui::SameLine();
            ImGui::PushID(static_cast<int>(i));
            if (Swatch("Pattern " + std::to_string(i + 1), textures[i], brush.pattern == shapes[i], {width, width})) {
                brush.pattern = shapes[i];
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopID();
        }
    }
};

void MapEditor::PatternSettings(const Frame& frame) {
    if (!ImGui::CollapsingHeader(brush_.pattern ? "Pattern brush###shape" : "Brush shape###shape")) return;
    if (ImGui::Button("Choose brush...", {-1, 0})) {
        if (!patterns_) patterns_ = std::make_shared<PatternShelf>(frame, doc_->catalog->files, doc_->catalog->maps[doc_->index].terrain);
        ImGui::OpenPopup("Patterns");
    }
    const auto display = ImGui::GetIO().DisplaySize;
    const auto side = std::min({540.f, display.x - 60, display.y - 120});
    ImGui::SetNextWindowSize({side, side + 50}, ImGuiCond_Appearing);
    if (ImGui::BeginPopup("Patterns")) {
        patterns_->Draw(brush_);
        ImGui::EndPopup();
    }
    if (ImGui::Button("Import PNG or TGA...", {-1, 0})) {
        constexpr SDL_DialogFileFilter filter{"Brush mask", "png;tga"};
        action_ = Action::ImportBrush;
        save_ = Dialog::Open(frame.window, filter);
    }
    Hint("Square brush mask. White applies full strength, black or transparent leaves terrain unchanged.");
    if (importedBrush_ != brush_.pattern && importedBrush_) {
        if (ImGui::Button("Use imported brush", {-1, 0})) brush_.pattern = importedBrush_;
    }
    if (brush_.pattern) {
        ImGui::SliderAngle("##rotation", &brush_.angle, -180, 180, "Angle %.0f°");
        if (ImGui::Button("Use round brush", {-1, 0})) brush_.pattern.reset();
    } else ImGui::SliderFloat("##hardness", &brush_.hardness, 0, 1, "Hardness %.2f", ImGuiSliderFlags_AlwaysClamp);
}

// Decode on a worker, upload in the UI command buffer. The worker never touches SDL GPU or ImGui.
struct MaterialShelf {
    SDL_GPUDevice* device{};
    std::vector<TerrainTile> tiles;
    std::map<std::string, SDL_GPUTexture*> thumbs;
    std::mutex mutex;
    std::vector<std::pair<std::string, Image>> ready;
    char search[100]{};
    std::string selected, error, folder;
    std::set<std::string> folders;
    struct Tiling {
        std::size_t layer{};
        float u{}, v{};
        bool operator==(const Tiling&) const = default;
    } source;
    float u{}, v{};
    std::atomic_bool stopping{};
    std::thread worker;

    MaterialShelf(const Frame& frame, const std::shared_ptr<const Catalog>& source, std::size_t index, const Land& land)
        : device(frame.device), tiles(TerrainPalette(source->files, source->maps[index].terrain)) {
        std::vector<std::string> paths;
        for (const auto& layer : PaintLayers(land)) paths.push_back(Key(layer.texture));
        for (const auto& tile : tiles) {
            paths.push_back(tile.path);
            folders.insert(Folder(tile.path));
        }
        worker = std::thread([this, source, index, paths = std::move(paths)] {
            std::map<std::string, bool> loaded;
            for (const auto& path : paths) {
                if (stopping.load(std::memory_order_relaxed)) break;
                if (!loaded.emplace(path, true).second) continue;
                Image image;
                try {
                    image = TerrainThumbnail(source->files, source->maps[index].terrain, path, 96);
                } catch (const std::exception&) {
                    // An unavailable thumbnail is disabled individually. Other libraries remain usable.
                }
                std::scoped_lock guard(mutex);
                ready.emplace_back(path, std::move(image));
            }
        });
    }
    ~MaterialShelf() {
        stopping.store(true, std::memory_order_relaxed);
        if (worker.joinable()) worker.join();
        for (auto [name, texture] : thumbs) {
            if (texture) SDL_ReleaseGPUTexture(device, texture);
        }
    }
    SDL_GPUTexture* Find(const std::string& path) const {
        const auto it = thumbs.find(path);
        return it == thumbs.end() ? nullptr : it->second;
    }
    void Upload(SDL_GPUCommandBuffer* commands) {
        decltype(ready) images;
        {
            std::scoped_lock guard(mutex);
            ready.swap(images);
        }
        for (const auto& [name, image] : images) thumbs.emplace(name, UploadThumbnail(device, commands, image));
    }
    void Filters() {
        const auto width = ImGui::GetContentRegionAvail().x;
        ImGui::SetNextItemWidth(width * 0.65f);
        ImGui::InputTextWithHint("##filter", "Search by texture, culture or land...", search, sizeof(search), ImGuiInputTextFlags_EscapeClearsAll);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1);
        if (!ImGui::BeginCombo("##folder", folder.empty() ? "All folders" : folder.c_str())) return;
        if (ImGui::Selectable("All folders", folder.empty())) folder.clear();
        for (const auto& name : folders) {
            if (ImGui::Selectable(name.c_str(), name == folder)) folder = name;
        }
        ImGui::EndCombo();
    }
    void Grid() {
        const auto query = Key(search);
        const auto available = ImGui::GetContentRegionAvail().x;
        const int columns = std::max(1, static_cast<int>(available / 112));
        const float width = (available - (columns - 1) * ImGui::GetStyle().ItemSpacing.x) / columns;
        int slot = 0;
        for (const auto& tile : tiles) {
            if (tile.path.find(query) == tile.path.npos) continue;
            if (!folder.empty() && Folder(tile.path) != folder) continue;
            if (slot++ % columns) ImGui::SameLine();
            ImGui::PushID(tile.path.c_str());
            auto* texture = Find(tile.path);
            if (Swatch(tile.path, texture, selected == tile.path, {width, 106}, sdk::TileLabel(tile.path))) {
                selected = tile.path;
                error.clear();
            }
            ImGui::PopID();
        }
        if (!slot) ImGui::TextWrapped("No matching materials. Try the name of a land, culture or surface.");
    }
};

void MapEditor::ApplyTile(bool add) {
    auto& state = *materials_;
    const auto& catalog = *doc_->catalog;
    const auto& entry = catalog.maps[doc_->index];
    try {
        if (add) brush_.layer = sculpt_.AddLayer(doc_->map, catalog, entry, state.selected);
        else if (!sculpt_.SetTexture(doc_->map, catalog, entry, brush_.layer, state.selected)) return;
        if (add) brush_.channel = PaintChannel::Coverage;
        canvas_.TerrainChanged(sculpt_, true);
        status_ = add ? "Layer added. Drag to paint it on the terrain." : "Layer texture replaced across the landscape.";
        ImGui::CloseCurrentPopup();
    } catch (const std::exception& error) {
        state.error = error.what();
    }
}

void MapEditor::MaterialLibrary() {
    auto& state = *materials_;
    const auto size = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowSize({std::min(760.f, size.x - 40), std::min(610.f, size.y - 40)}, ImGuiCond_Appearing);
    bool open = true;
    if (!ImGui::BeginPopupModal("Terrain materials", &open, ImGuiWindowFlags_NoSavedSettings)) return;
    state.Filters();
    ImGui::TextDisabled("%zu installed textures    /    %zu of %zu layers used", state.tiles.size(), PaintLayers(doc_->map).size(), PaintMask{}.size());
    if (ImGui::BeginChild("Materials", {0, -125})) state.Grid();
    ImGui::EndChild();
    Rule();
    const bool room = CanAddLayer(doc_->map);
    const auto& entry = doc_->catalog->maps[doc_->index];
    const auto activeLayer = TerrainTilePath(doc_->catalog->files, entry.terrain, PaintLayers(doc_->map)[brush_.layer].texture);
    const auto name = sdk::TileLabel(state.selected) + "    /    " + Folder(state.selected);
    ImGui::TextColored(mint, "%s", name.c_str());
    if (!state.error.empty()) ImGui::TextColored(warning, "%s", state.error.c_str());
    else if (!room) ImGui::TextColored(warning, "Layer limit reached. Replace a texture to use this material.");
    else ImGui::TextDisabled("Add an empty layer for painting, or replace %s everywhere on this map.", sdk::TileLabel(activeLayer).c_str());
    ImGui::BeginDisabled(!state.Find(state.selected) || sculpt_.Active() || Busy());
    ImGui::BeginDisabled(!room);
    if (ImGui::Button("Add paint layer")) ApplyTile(true);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(Key(activeLayer) == state.selected);
    if (ImGui::Button("Replace layer texture")) ApplyTile(false);
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void MapEditor::PaintSettings(const Frame& frame) {
    const auto& layers = PaintLayers(doc_->map);
    if (!CanPaint(doc_->map)) return;
    if (!materials_) materials_ = std::make_shared<MaterialShelf>(frame, doc_->catalog, doc_->index, doc_->map);
    auto& state = *materials_;
    state.Upload(frame.commands);
    Label("PAINT LAYER");
    const auto width = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 3) / 4;
    for (std::size_t i = 0; i < layers.size(); ++i) {
        if (i % 4) ImGui::SameLine();
        ImGui::PushID(static_cast<int>(i));
        const auto path = Key(layers[i].texture);
        if (Swatch(path, state.Find(path), i == brush_.layer, {width, width})) brush_.layer = i;
        ImGui::PopID();
    }
    const auto& layer = layers[brush_.layer];
    ImGui::TextColored(mint, "%zu   %s", brush_.layer + 1, sdk::TileLabel(layer.texture).c_str());
    Hint(layer.texture);
    if (state.tiles.empty()) ImGui::TextWrapped("Open the game folder to load the terrain texture library.");
    else if (ImGui::Button("Browse all textures...", {-1, 0})) {
        state.selected = TerrainTilePath(doc_->catalog->files, doc_->catalog->maps[doc_->index].terrain, layer.texture);
        state.error.clear();
        state.search[0] = 0;
        state.folder.clear();
        ImGui::OpenPopup("Terrain materials");
    }
    MaterialLibrary();
    Label("OPACITY");
    ImGui::SliderFloat("##opacity", &brush_.opacity, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
}

void MapEditor::ImportBrush(const std::string& path) {
    const auto file = Path(path);
    if (std::filesystem::file_size(file) > 32 * 1024 * 1024) throw std::runtime_error("Brush masks must be 32 MiB or smaller.");
    importedBrush_ = DecodeBrush(Asset("", file, Bytes()).Read().data);
    brush_.pattern = importedBrush_;
    status_ = "Brush loaded from " + Utf8(file.filename());
}

static void PaintChannels(Brush& brush, const Land& map) {
    const auto half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * .5f;
    const bool erase = CanEraseLayer(map, brush.layer);
    if (!erase && brush.channel == PaintChannel::Erase) brush.channel = PaintChannel::Coverage;
    if (Choice("Texture", brush.channel == PaintChannel::Coverage, half)) brush.channel = PaintChannel::Coverage;
    ImGui::SameLine();
    ImGui::BeginDisabled(!erase);
    if (Choice("Erase", brush.channel == PaintChannel::Erase, half)) brush.channel = PaintChannel::Erase;
    ImGui::EndDisabled();
    Hint(erase ? "Fade this layer to reveal the underlying material." : "Keep at least one base material.");
    if (Choice("Colour", brush.channel == PaintChannel::Tint, half)) brush.channel = PaintChannel::Tint;
    ImGui::SameLine();
    if (Choice("Restore", brush.channel == PaintChannel::Restore, half)) brush.channel = PaintChannel::Restore;
    Hint("Brush the original colour back onto this layer. Coverage stays unchanged.");
}

static void PaintPicker(Brush& brush) {
    const auto label = brush.PaintingColour() ? "Pick colour" : "Pick layer";
    if (Choice(brush.pickNext ? "Click map or Esc" : label, brush.pickNext, -1)) brush.pickNext = !brush.pickNext;
    if (!brush.PaintingColour()) {
        ImGui::TextWrapped("Alt + click picks the strongest layer.");
        return;
    }
    float rgb[3]{};
    for (int i = 0; i < 3; ++i) rgb[i] = brush.colour[i] / 255.f;
    ImGui::SetNextItemWidth(-1);
    if (ImGui::ColorEdit3("##modulation", rgb, ImGuiColorEditFlags_Uint8 | ImGuiColorEditFlags_DisplayRGB)) {
        for (int i = 0; i < 3; ++i) brush.colour[i] = static_cast<std::uint8_t>(std::lround(std::clamp(rgb[i], 0.f, 1.f) * 255));
        brush.channel = PaintChannel::Tint;
    }
    ImGui::TextWrapped("Alt + click samples this layer’s colour. Tint is visible where the layer has coverage.");
}

// List the topmost layer first.
void MapEditor::LayerStack() {
    const auto& layers = PaintLayers(doc_->map);
    for (std::size_t i = layers.size(); i-- > 0;) {
        const auto& layer = layers[i];
        const auto pos = ImGui::GetCursorScreenPos();
        const auto width = ImGui::GetContentRegionAvail().x;
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::Selectable("##layer", brush_.layer == i, 0, {width, 24})) brush_.layer = i;
        Hint(layer.texture);
        const auto type = sdk::LayerLabel(layer);
        const auto name = std::to_string(i + 1) + "   " + sdk::TileLabel(layer.texture);
        RowText({pos.x + 3, pos.y + 3}, width - 54, name, brush_.layer == i ? mint : ImGui::GetStyleColorVec4(ImGuiCol_Text), 14);
        RowText({pos.x + width - 46, pos.y + 3}, 46, type, muted, 13);
        ImGui::PopID();
    }
}

static bool TilingFields(MaterialShelf& shelf, const Land& map, std::size_t index) {
    const auto& layer = PaintLayers(map)[index];
    const MaterialShelf::Tiling source{index, std::abs(layer.uTiling), std::abs(layer.vTiling)};
    if (shelf.source != source) {
        shelf.source = source;
        shelf.u = source.u;
        shelf.v = source.v;
    }
    Label("TEXTURE TILING");
    Hint("Repeats per terrain sample. Larger values make details smaller. V keeps the game’s inverted axis.");
    ImGui::PushItemWidth(-1);
    ImGui::DragFloat("##tileU", &shelf.u, .00025f, .001f, 1, "U   %.5f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::DragFloat("##tileV", &shelf.v, .00025f, .001f, 1, "V   %.5f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::PopItemWidth();
    ImGui::BeginDisabled(shelf.u == source.u && shelf.v == source.v);
    const bool apply = ImGui::Button("Apply tiling", {-1, 0});
    ImGui::EndDisabled();
    return apply;
}

static bool RemoveButton(bool enabled) {
    ImGui::BeginDisabled(!enabled);
    if (ImGui::Button("Remove layer...", {-1, 0})) ImGui::OpenPopup("Remove material");
    ImGui::EndDisabled();
    if (!ImGui::BeginPopup("Remove material")) return false;
    ImGui::TextUnformatted("Remove this material across the entire map?");
    ImGui::TextDisabled("You can undo this edit.");
    const bool remove = ImGui::Button("Remove layer");
    ImGui::SameLine();
    if (ImGui::Button("Keep layer") || remove) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    return remove;
}

void MapEditor::LayerSettings() {
    auto& map = doc_->map;
    auto& i = brush_.layer;
    const auto half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * .5f;
    ImGui::BeginDisabled(!CanMoveLayer(map, i, i + 1));
    const bool up = ImGui::Button("Move up", {half, 0});
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!CanMoveLayer(map, i, i - 1));
    const bool down = ImGui::Button("Move down", {half, 0});
    ImGui::EndDisabled();
    const bool remove = RemoveButton(CanRemoveLayer(map, i));
    Rule();
    const bool apply = TilingFields(*materials_, map, i);
    if (up || down) {
        const auto target = up ? i + 1 : i - 1;
        if (!sculpt_.MoveLayer(map, i, target)) return;
        i = target;
    } else if (remove) {
        if (!sculpt_.RemoveLayer(map, i)) return;
        i = std::min(i, PaintLayers(map).size() - 1);
    } else if (!apply || !sculpt_.SetTiling(map, i, materials_->u, materials_->v)) return;
    canvas_.TerrainChanged(sculpt_, true);
    status_ = "Terrain layers updated.";
}

void MapEditor::PaintProperties() {
    if (!materials_) return;
    ImGui::BeginDisabled(Busy() || sculpt_.Active() || change_ || play_);
    Label("PAINT CHANNEL", 15, mint);
    PaintChannels(brush_, doc_->map);
    PaintPicker(brush_);
    Rule();
    Label("MATERIAL STACK");
    Hint("Top layers draw last. Move materials inside their base or grass group.");
    LayerStack();
    try {
        LayerSettings();
    } catch (const std::exception& error) {
        status_ = error.what();
    }
    ImGui::EndDisabled();
    Rule();
    if (ImGui::CollapsingHeader("Navigator")) canvas_.Navigator(doc_->map);
}

void MapEditor::SurfaceOptions() {
    auto& options = canvas_.options;
    if (!doc_->map.scene.terrain) return;
    Label("TERRAIN VIEW");
    int index = static_cast<int>(options.terrainView);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::Combo("##surface", &index, "Sunlight\0Unlit colour\0Elevation contours\0")) {
        options.terrainView = static_cast<TerrainView>(index);
        canvas_.dirty = true;
    }
    if (options.terrainView == TerrainView::Albedo) return;
    ImGui::SetNextItemWidth(-1);
    if (ImGui::SliderAngle("##sun", &options.sunAzimuth, -180, 180, "Sun %.0f°")) canvas_.dirty = true;
    if (options.terrainView != TerrainView::Contours) return;
    ImGui::SetNextItemWidth(-1);
    if (ImGui::SliderFloat("##interval", &options.contourInterval, 1, 30, "%.1f m", ImGuiSliderFlags_AlwaysClamp)) canvas_.dirty = true;
}
}  // namespace studio::land
