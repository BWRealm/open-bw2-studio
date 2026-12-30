#include "StudioBridge.h"
#include "MapEditor.h"
#include "assets/Dialog.h"
#include "assets/Output.h"
#include "land/Heightmap.h"
#include "rendering/Widgets.h"

namespace studio::land {
namespace {
constexpr SDL_DialogFileFilter rawFilter{"16-bit RAW heightmap", "raw"};
constexpr SDL_DialogFileFilter pngFilter{"16-bit grayscale PNG", "png"};
constexpr SDL_DialogFileFilter heightFilter{"16-bit PNG or RAW heightmap", "png;raw"};
constexpr SDL_DialogFileFilter terFilter{"Terrain copy", "ter"};

std::string WithSuffix(const std::string& name, const char* suffix) {
    return Key(Utf8(Path(name).extension())) == suffix ? name : name + suffix;
}

std::vector<std::uint8_t> ReadHeights(const std::string& name) {
    const auto path = Path(name);
    const auto type = Key(Utf8(path.extension()));
    const auto file = Asset("", path, Bytes()).Read();
    if (type == ".png") return DecodeHeightPng(file.data);
    if (type != ".raw") throw std::runtime_error("Choose a .png or .raw heightmap.");
    if (file.data.size() != kRawHeightBytes) throw std::runtime_error("Expected " + std::to_string(kRawHeightBytes) + " bytes of 16-bit RAW height data.");
    return {file.data.begin(), file.data.end()};
}
}  // namespace

void MapEditor::TerrainMenu(SDL_Window* window) {
    ImGui::SameLine(359);
    ImGui::SetCursorPosY(12);
    ImGui::BeginDisabled(Busy());
    if (ImGui::Button(MapChanged() ? "Land *" : "Land", {89, 32})) ImGui::OpenPopup("Terrain exchange");
    Hint("Create a land, edit terrain or save a new map folder");
    if (ImGui::BeginPopup("Terrain exchange")) {
        LandMenu(window);
        ImGui::BeginDisabled(!doc_);
        Label("HEIGHTMAP", 14, mint);
        ImGui::TextDisabled("%u x %u  /  16-bit  /  No rescaling", sdk::resolution, sdk::resolution);
        if (ImGui::MenuItem("Export grayscale PNG...")) {
            action_ = Action::ExportPng;
            save_ = Dialog::Save(window, pngFilter, doc_->map.scene.title + ".png");
        }
        Hint("Keep the image in 16-bit grayscale mode when editing. Disable color conversion and transparency.");
        if (ImGui::MenuItem("Export RAW...")) {
            action_ = Action::ExportRaw;
            save_ = Dialog::Save(window, rawFilter, doc_->map.scene.title + ".raw");
        }
        Hint("Unsigned little-endian samples with the same row order as PNG.");
        if (ImGui::MenuItem("Import PNG or RAW to TER copy...")) {
            action_ = Action::OpenHeightmap;
            save_ = Dialog::Open(window, heightFilter);
        }
        ImGui::Separator();
        ImGui::TextUnformatted("A copy keeps current material edits and the water level.");
        ImGui::TextColored(warning, "Review navigation, shadows and coastlines.");
        ImGui::TextDisabled("Scene placements are saved separately.");
        ImGui::EndDisabled();
        ImGui::EndPopup();
    }
    ImGui::EndDisabled();
}

void MapEditor::TerrainFile(SDL_Window* window, const std::string& name) {
    if (action_ == Action::HeightsSaved) {
        sculpt_.MarkSaved();
        status_ = "Saved " + name + "   /   Review navigation and coastlines.";
        return;
    }
    if (action_ == Action::SaveHeights) {
        const auto path = WithSuffix(name, ".ter");
        const auto& entry = doc_->catalog->maps.at(doc_->index);
        const auto* file = doc_->catalog->files.Find(entry.terrain);
        if (!file) throw std::runtime_error("Terrain source unavailable.");
        status_ = "Saving terrain and verifying heights...";
        save_ = std::async(std::launch::async, [this, path, source = *file] {
            WriteNewFile(Path(path), sculpt_.TerrainCopy(doc_->map, source.Read().data));
            return path;
        });
        action_ = Action::HeightsSaved;
        return;
    }
    if (action_ == Action::Finished) {
        status_ = "Saved " + name;
        return;
    }
    if (action_ == Action::OpenHeightmap) {
        raw_ = ReadHeights(name);
        action_ = Action::SaveTerrain;
        save_ = Dialog::Save(window, terFilter, doc_->map.scene.title + "-edited.ter");
        return;
    }
    if (action_ == Action::ExportRaw || action_ == Action::ExportPng) {
        const bool png = action_ == Action::ExportPng;
        const auto path = WithSuffix(name, png ? ".png" : ".raw");
        status_ = "Exporting heightmap...";
        save_ = std::async(std::launch::async, [path, png, raw = ExportRaw(doc_->map.terrain)] {
            if (png) WriteNewFile(Path(path), EncodeHeightPng(raw));
            else WriteNewFile(Path(path), raw);
            return path;
        });
        action_ = Action::Finished;
    } else {
        const auto path = WithSuffix(name, ".ter");
        const auto& entry = doc_->catalog->maps.at(doc_->index);
        const auto* file = doc_->catalog->files.Find(entry.terrain);
        if (!file) throw std::runtime_error("Terrain source unavailable.");
        status_ = "Verifying terrain copy...";
        save_ = std::async(std::launch::async, [this, path, source = *file, raw = std::move(raw_)] {
            const auto current = sculpt_.TerrainCopy(doc_->map, source.Read().data);
            WriteNewFile(Path(path), ImportRaw(current, raw));
            return path;
        });
        action_ = Action::Finished;
    }
}
}  // namespace studio::land
