#include "StudioBridge.h"
#include "MapEditor.h"
#include "assets/Dialog.h"
#include "assets/Output.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <cmath>

namespace studio::land {
namespace {
constexpr SDL_DialogFileFilter filter{"16-bit grayscale heights", "png"};
constexpr int side = HeightWorkspace::side;
constexpr int limit = HeightImage::limit;
constexpr auto title = "Larger terrain";

ImU32 Colour(float h, float water, float slope) {
    if (h <= water) return IM_COL32(32, 85, 119, 255);
    const float t = std::clamp((h - water) / 175.f, 0.f, 1.f);
    const float shade = std::clamp(1.f + slope * .02f, .55f, 1.2f);
    return ImGui::ColorConvertFloat4ToU32({(.25f + t * .52f) * shade, (.54f + t * .21f) * shade, (.36f + t * .34f) * shade, 1});
}

void Relief(const HeightWorkspace& sheet, const Ground& ground, ImVec2 p, float step) {
    auto* draw = ImGui::GetWindowDrawList();
    const int cells = ImGui::GetIO().BackendFlags & ImGuiBackendFlags_RendererHasVtxOffset ? 220 : 105;
    const auto stride = std::max(sheet.Width(), sheet.Depth()) / static_cast<float>(cells);
    const auto unit = sdk::HeightScale(ground);
    for (int j = 0; j < cells && j * stride < sheet.Depth(); ++j) {
        const int z = static_cast<int>(j * stride);
        for (int i = 0; i < cells && i * stride < sheet.Width(); ++i) {
            const int x = static_cast<int>(i * stride);
            const float h = unit * sheet.Sample(x, z);
            const float west = unit * sheet.Sample(std::max(0, x - static_cast<int>(stride)), z);
            const ImVec2 a(p.x + i * stride * step, p.y + j * stride * step);
            const ImVec2 b(a.x + stride * step + .5f, a.y + stride * step + .5f);
            draw->AddRectFilled(a, b, Colour(h, sdk::SeaLevel(ground), h - west));
        }
    }
}

void OffsetSlider(const char* label, const char* format, int& offset, int size) {
    ImGui::BeginDisabled(size == side);
    ImGui::SetNextItemWidth(-1);
    ImGui::SliderInt(label, &offset, 0, size - side, format, ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
}
}  // namespace

bool MapEditor::ConfirmClose(SDL_Window* window) {
    if (Busy()) return false;
    if (heights_.Dirty() && !ScriptPane::Discard(window, "Discard unsaved changes in the larger terrain workspace?")) return false;
    return scripts_.ConfirmClose(window, MapChanged());
}

void MapEditor::HeightFile(const std::string& path) {
    if (action_ == Action::SheetSaved) {
        heights_.MarkSaved();
        sheetMessage_ = "Saved " + path;
        return;
    }
    if (action_ == Action::OpenSheet) {
        const Asset file("", Path(path), Bytes());
        if (std::filesystem::file_size(file.source) > (64u << 20)) throw std::runtime_error("Heightmap PNG exceeds 64 MiB.");
        heights_.Load(HeightImage::Read(file.Read().data));
        sheetMessage_ = "Loaded " + path;
        return;
    }
    const auto dest = Key(Utf8(Path(path).extension())) == ".png" ? path : path + ".png";
    action_ = Action::SheetSaved;
    sheetMessage_ = "Saving height workspace...";
    save_ = std::async(std::launch::async, [dest, image = heights_.Image()] {
        WriteNewFile(Path(dest), image.Encode());
        return dest;
    });
}

void MapEditor::HeightPreview() {
    if (heights_.Empty()) return ImGui::TextWrapped("Create a workspace around this map or open a 16-bit grayscale PNG.");
    const int w = heights_.Width(), d = heights_.Depth();
    const auto step = std::min(382.f, ImGui::GetContentRegionAvail().x) / std::max(w, d);
    const auto p = ImGui::GetCursorScreenPos();
    const ImVec2 size{w * step, d * step};
    ImGui::InvisibleButton("##region", size);
    if (ImGui::IsItemActive()) {
        const auto cursor = ImGui::GetMousePos();
        heights_.Select(static_cast<int>((cursor.x - p.x) / step) - side / 2, static_cast<int>((cursor.y - p.y) / step) - side / 2);
    }
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(p, {p.x + size.x, p.y + size.y}, true);
    Relief(heights_, doc_->map.terrain, p, step);
    const ImVec2 a{p.x + heights_.X() * step, p.y + heights_.Z() * step};
    const ImVec2 b{a.x + side * step, a.y + side * step};
    draw->AddRectFilled(a, b, IM_COL32(118, 255, 203, 35));
    draw->AddRect(a, b, IM_COL32(7, 28, 39, 245), 0, 0, 4);
    draw->AddRect(a, b, IM_COL32(140, 255, 218, 255), 0, 0, 2);
    draw->PopClipRect();
    ImGui::Text("%d x %d   /   %.2f x %.2f km", w, d, (w - 1) * sdk::gridStep / 1000, (d - 1) * sdk::gridStep / 1000);
    int x = heights_.X(), z = heights_.Z();
    OffsetSlider("##X", "X   %d", x, w);
    OffsetSlider("##Z", "Z   %d", z, d);
    heights_.Select(x, z);
}

void MapEditor::HeightActions(SDL_Window* window) {
    const auto replace = [&] { return !heights_.Dirty() || ScriptPane::Discard(window, "Replace the unsaved height workspace?"); };
    Label("WORKSPACE SIZE", 14, mint);
    ImGui::PushItemWidth(-1);
    ImGui::SliderInt("##width", &sheetWidth_, side, limit, "Width   %d", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderInt("##depth", &sheetDepth_, side, limit, "Depth   %d", ImGuiSliderFlags_AlwaysClamp);
    ImGui::DragFloat("##base", &outsideHeight_, .25f, 0, sdk::heightLimit, "Outside   %.2f m", ImGuiSliderFlags_AlwaysClamp);
    ImGui::PopItemWidth();
    if (ImGui::Button("Create around map", {-1, 0}) && replace()) {
        heights_.Create(sheetWidth_, sheetDepth_, doc_->map.terrain, outsideHeight_);
        sheetMessage_.clear();
    }
    if (ImGui::Button("Open PNG...", {-1, 0}) && replace()) {
        action_ = Action::OpenSheet;
        save_ = Dialog::Open(window, filter);
    }
    ImGui::BeginDisabled(heights_.Empty());
    if (ImGui::Button(heights_.Dirty() ? "Save PNG copy... *" : "Save PNG copy...", {-1, 0})) {
        action_ = Action::SaveSheet;
        save_ = Dialog::Save(window, filter, "Terrain.png");
    }
    Rule();
    const auto side = std::to_string(sdk::resolution);
    Label((side + " x " + side + " REGION").c_str(), 14, mint);
    ImGui::TextWrapped("Drag to choose a region. Preview it, apply and sculpt, then store it back here.");
    if (Choice("Preview on map", true, -1)) {
        ChooseTool(Tool::Patch);
        patch_.LoadRegion(heights_.Region(doc_->map.terrain));
        ImGui::CloseCurrentPopup();
    }
    if (ImGui::Button("Store map heights here", {-1, 0})) {
        heights_.Store(doc_->map.terrain);
        sheetMessage_ = "Current map heights stored at the selected origin.";
    }
    ImGui::BeginDisabled(!heights_.CanUndo());
    if (ImGui::Button("Undo last store", {-1, 0})) {
        heights_.Undo();
        sheetMessage_ = "Previous region restored.";
    }
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    if (ImGui::Button("Close", {-1, 0})) ImGui::CloseCurrentPopup();
}

void MapEditor::HeightDialog(SDL_Window* window) {
    if (!doc_) return;
    if (openHeights_) {
        openHeights_ = false;
        ImGui::OpenPopup(title);
    }
    const auto size = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowSize({std::min(716.f, size.x - 24), std::min(627.f, size.y - 24)});
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_NoResize)) return;
    ImGui::BeginDisabled(Busy());
    ImGui::TextWrapped("Only heights move. Materials, objects, roads and scripts keep their map coordinates. Save the workspace PNG separately.");
    Rule();
    const auto width = ImGui::GetContentRegionAvail().x;
    ImGui::BeginChild("Region", {width - 266, 490});
    HeightPreview();
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("Height controls", {0, 490});
    HeightActions(window);
    ImGui::EndChild();
    if (!sheetMessage_.empty()) ImGui::TextWrapped("%s", sheetMessage_.c_str());
    ImGui::EndDisabled();
    ImGui::EndPopup();
}
}  // namespace studio::land
