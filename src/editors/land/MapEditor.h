#pragma once

#include "Play.h"
#include "editors/challenge/ScriptPane.h"
#include "ScriptMap.h"
#include "PlacementHistory.h"
#include "RoadTool.h"
#include "WallTool.h"
#include "WalkTool.h"
#include "PatchTool.h"
#include "PlacementMode.h"
#include "land/PlacementEdit.h"
#include "land/Sculpt.h"
#include "land/HeightWorkspace.h"

#include <future>

namespace studio::land {
struct MaterialShelf;
struct PatternShelf;
class MapEditor {
public:
    MapEditor(SDL_GPUDevice* device, const std::string& path, bool challenge = false);
    void Draw(const Frame& frame);
    bool ConfirmClose(SDL_Window* window);
    void OpenSource(const std::string& path) { if (!path.empty()) Open(path); }
    bool Playing() const { return play_ != nullptr; }
    bool ChallengeVisible() const { return scripts_.visible; }
    void StopPreview() { scripts_.StopPreview(); }
    bool HasMapChanges() const { return MapChanged() || heights_.Dirty(); }
    bool HasScriptChanges() const { return scripts_.Dirty(); }
    void ShowChallenge(bool show) {
        if (scripts_.visible != show) {
            StopPreview();
            scripts_.visible = show;
            scripts_.hidden = false;
            markers_.Cancel();
        }
    }

private:
    struct Document {
        std::shared_ptr<const Catalog> catalog;
        std::size_t index{};
        Land map;
    };
    Canvas canvas_;
    ScriptPane scripts_;
    ScriptMap markers_;
    std::size_t markerTab_{};
    bool showMarkers_ = true, showDetails_{};
    void WorkspaceToggle();
    void WorkspaceBar();
    void WorkspaceDock(const Frame& frame);
    void ToolControls(const Frame& frame);
    void InsertActions(Point pin);
    void SourcePoint();
    void WorkspaceStatus();
    bool WithTools() const { return scripts_.visible && tool_ != Tool::Library; }
    PlacementHistory placements_;
    RoadTool roads_;
    WallTool walls_;
    WalkTool walk_;
    PatchTool patch_;
    HeightWorkspace heights_;
    bool openHeights_{};
    int sheetWidth_ = 2048, sheetDepth_ = 2048;
    float outsideHeight_{};
    std::string sheetMessage_;
    void HeightDialog(SDL_Window* window);
    void HeightActions(SDL_Window* window);
    void HeightFile(const std::string& path);
    void HeightPreview();
    enum class Tool { Library, Sculpt, Objects, Roads, Walls, Walk, Patch, Forest };
    const char* BackLabel() const { return scripts_.visible ? "Back to script points" : "Back to library"; }
    const char* ShortBackLabel() const { return scripts_.visible ? "Points" : "Library"; }
    bool ShowMapSave() const;
    float DockWidth(float width, float height) const;
    void DrawEditing(const Frame& frame);
    bool PaletteReady();
    void ForestPanel();
    void ForestSpecies();
    void ForestSettings();
    void Plant(Point centre);
    void ForestChoice();
    void ObjectCanvas(const Frame& frame, Canvas::ScriptEditing* script);
    ForestBrush forest_;
    bool planting_{}, repeatForest_{};
    char speciesSearch_[96]{};
    std::vector<unsigned> forests_;
    Tool tool_{};
    Sculpt sculpt_;
    Brush brush_;
    bool openStarter_{}, newProject_{}, openProjectDialog_{}, includeSource_{};
    bool emptyLand_{};
    std::vector<SourceOverride> savingScripts_;
    char projectName_[49]{"NewLand"}, paletteSearch_[96]{};
    float projectHeight_ = 20, projectWater_ = 10;
    std::vector<PlacementType> palette_;
    std::vector<unsigned> towns_;
    unsigned townId_{};
    PlacementMode placement_;
    std::future<std::vector<PlacementType>> loadingPalette_;
    void ChooseTool(Tool tool);
    void RefreshTools();
    void BrushPanel(const Frame& frame);
    void WallPanel();
    void WallProperties();
    void WallHistoryTools();
    void PatchPanel(SDL_Window* window);
    void PatchProperties();
    void WalkPanel(SDL_Window* window);
    void WalkFile(const std::string& file);
    void WalkExchange(SDL_Window* window);
    void WalkProperties();
    void WalkHistoryTools();
    void RoadPanel();
    void RoadOptions();
    void RoadVisibility();
    void RoadRow(std::size_t index);
    bool RoadSettings();
    std::optional<float> editingBuild_;
    void RoadProperties();
    void RoadList();
    void RoadActions();
    void RoadHistoryTools();
    void SaveMapDialog();
    bool UnfinishedEdit() const;
    void SaveRevision();
    struct Revision {
        std::string parent, base, scene;
        bool scripts{};
    };
    Revision lastSave_, pendingSave_;
    void WaterSettings();
    std::shared_ptr<MaterialShelf> materials_;
    std::shared_ptr<PatternShelf> patterns_;
    std::shared_ptr<const Image> importedBrush_;
    void PatternSettings(const Frame& frame);
    void BrushModes();
    void PaintProperties();
    void LayerStack();
    void LayerSettings();
    void PaintSettings(const Frame& frame);
    void MaterialLibrary();
    void ApplyTile(bool add);
    void SurfaceOptions();
    void HistoryTools();
    void BrushUndo(bool undo);
    void NewProjectDialog(SDL_Window* window);
    void ProjectFolder(const std::string& parent, bool revision = false);
    void LandMenu(SDL_Window* window);
    void LandTools();
    void PatchImports(SDL_Window* window);
    bool SheetAction() const;
    void ObjectTools();
    void TownChoice();
    void ModelList();
    void ObjectPanel();
    void SelectedActions(std::size_t index);
    void Place(Point p);
    void Duplicate(std::size_t index);
    void Remove(std::size_t index);
    void ObjectsChanged(int index);
    bool SceneChanged() const { return placements_.Dirty(); }
    bool FilesChanged() const { return sculpt_.Dirty() || roads_.history.Dirty() || walls_.history.Dirty() || walk_.history.Dirty(); }
    bool MapChanged() const { return SceneChanged() || FilesChanged(); }
    std::unique_ptr<Document> doc_;
    std::unique_ptr<PlaySession> play_;
    std::future<std::unique_ptr<Document>> pending_;
    enum class Action { Scene, OpenHeightmap, ExportRaw, ExportPng, SaveTerrain, Finished, NewLand, SaveLand, LandSaved,
                        SaveHeights, HeightsSaved, ImportWalk, ExportWalk, ImportPatch, ImportBrush, OpenSheet, SaveSheet, SheetSaved };
    Action action_{Action::Scene};
    std::future<std::string> save_;
    std::vector<std::uint8_t> raw_;
    std::function<void()> change_;
    std::string status_;
    char search_[128]{}, query_[128]{};
    std::vector<int> filtered_;
    bool initial_{true}, jump_{}, missingOnly_{};
    void Open(const std::string& path);
    void Select(std::size_t i);
    void Poll();
    void TerrainHistoryTools();
    void ImportBrush(const std::string& path);
    void SaveResult(SDL_Window* window, const std::string& result);
    void PollSave(SDL_Window* window);
    void TerrainMenu(SDL_Window* window);
    void TerrainFile(SDL_Window* window, const std::string& name);
    void SaveButton(SDL_Window* window);
    void PlayButton(SDL_GPUDevice* device);
    void Request(std::function<void()> change);
    void Confirm();
    void Inspect();
    void SnapPlacement(std::size_t index);
    void Move(std::size_t index, Pose pose, unsigned field = 0);
    void Replay(bool undo);
    void PlacementTools();
    void PlacementCanvas(const Frame& frame);
    void Filter();
    void Header(const Frame& frame);
    void Browser();
    void ToolButtons();
    void Shortcuts(SDL_Window* window);
    void CanvasKeys();
    bool EscapeTool();
    void ToolProperties();
    void EditCanvas(const Frame& frame, Canvas::ScriptEditing* script);
    void NavigationWarnings() const;
    void MapStatus(float width);
    void ToolPane(const Frame& frame, float left, float base);
    void CanvasPane(const Frame& frame, float x, float width, float base);
    void CreateProject(const std::string& parent);
    void SourceOptions();
    void Layers();
    void Toolbar();
    void ObjectRow(int i);
    void List();
    void Properties();
    double copiedUntil_{};
    bool Busy() const { return pending_.valid() || save_.valid() || scripts_.Busy(); }
    void PinBar();
    void Message(float width);
    void Status(float width);
    void Panes(const Frame& frame);
};
}  // namespace studio::land
