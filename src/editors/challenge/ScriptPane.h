#pragma once

#include "StudioBridge.h"
#include "editors/land/Canvas.h"
#include "ScriptAI.h"
#include "ScriptPlayback.h"
#include "challenge/Assist.h"
#include "challenge/SDK.h"
#include "challenge/Search.h"
#include "land/SourceTabs.h"

#include <future>

struct ImGuiWindow;

namespace studio::land {
class ScriptPane {
public:
    explicit ScriptPane(AssistantClient client = {});
    bool visible{}, hidden{};
    static constexpr float divider = 12;
    float Split(float width, float y, float height, bool hasMap, float minMap = 278, bool allowToggle = true);
    void Bind(const Library& files, const Entry& entry, bool openStarter);
    void OpenDocument(const std::filesystem::path& path);
    void RecoverFile(const std::filesystem::path& path, bool expansion);
    std::string_view VisibleSource() const { return page_.active ? page_.text : Source().text; }
    bool HasBuild() const { return !output_.empty(); }
    const challenge::Document& Source() const { return tabs_.Current().doc; }
    const std::string& Title() const { return tabs_.Current().name; }
    std::size_t LinkedCount() const { return tabs_.CountLinked(project_); }
    std::vector<SourceOverride> ProjectEdits() const { return tabs_.Capture(project_); }
    void MarkExported(std::span<const SourceOverride> saved);
    bool Dirty() const { return tabs_.Dirty(); }
    bool Busy() const { return file_.valid() || sdkBuild_.valid() || assistant_.Active(); }
    static bool Discard(SDL_Window* window, const char* message);
    bool ConfirmClose(SDL_Window* window, bool sceneDirty) const;
    void Draw(SDL_Window* window, Canvas& canvas, const Land* map, bool mapShown = true);
    bool Previewing() const { return playback_.Active(); }
    void StopPreview();
    void DrawPreview(Canvas& canvas, SDL_GPUCommandBuffer* commands, const Land& map);
    std::size_t CurrentId() const { return tabs_.Current().id; }
    bool InsertPin(Point pin, bool height);
    void MapEvent(Canvas& canvas, ScriptMap& markers);
    Canvas::ScriptEditing Overlay(ScriptMap& tool, bool passive) const { return {Source(), tool, selected_, keepY_, passive}; }
    std::size_t Additions() const { return tabs_.AddedCount(project_); }

private:
    ScriptPlayback playback_;
    std::vector<std::string> arguments_;
    void PreviewControls(const Canvas& canvas, const Land* map, bool mapShown);
    void PreviewParameters();
    enum class Action { LoadText, SaveText, LoadCode, SaveCode, RecoverBase, RecoverExpansion, ImportSources, ExportSources, SDKFolder, Runner };
    enum class Drawer { Closed, Problems, Debug };
    static constexpr float defaultFont = 18, defaultSplit = 0.54f;
    Action action_{};
    Drawer drawer_{};
    std::future<challenge::SDKResult> sdkBuild_;
    std::string sdk_, runner_, sdkLog_;
    bool sdkProject_{};
    ScriptAI assistant_;
    challenge::Span selection_;
    challenge::SearchMode searchMode_{challenge::SearchMode::Text};
    challenge::SearchResult hits_;
    std::optional<challenge::Span> locate_;
    std::string search_;
    std::future<challenge::SearchResult> searching_;
    std::string searchError_;
    bool searchDirty_{true}, projectSearch_{};
    bool UpdateSearch();
    void SearchOptions();
    void VisitMatch(const challenge::SearchHit& hit);
    void Find();
    void Matches();
    void Locate(ImGuiInputTextCallbackData& edit);
    void BeginFind(bool project);
    Point picked_{};
    int elevation_{};
    float heightOffset_{};
    void PinSettings(Canvas& canvas, const Ground& terrain);
    void Bookmarks(Canvas& canvas);
    void StorePin(const Canvas& canvas);
    void BookmarkActions(Canvas& canvas);
    std::size_t bookmark_{};
    std::string pinName_, pinMessage_;
    void PinFields(Canvas& canvas, const Ground& terrain, bool triple);
    bool LinkedSource() const;
    struct Part {
        std::string file, name;
        std::size_t begin{}, end{};
        bool empty{};
    };
    enum class Scope { Project, File, Script };
    struct Page {
        std::vector<Part> parts;
        std::size_t tab{}, index{}, begin{}, end{}, firstLine{};
        std::string text;
        Scope scope{Scope::File};
        bool active{}, invalid{};
    } page_;
    void RefreshPage();
    void ChoosePage(std::size_t index, Scope scope, bool focus = true);
    void NavigatePage(std::size_t offset, bool isolate = false);
    void SectionBar();
    void BodyStatus();
    void CommitPage();
    void FolderDialog(const std::filesystem::path& path);
    bool Recovered() const;
    void ShowFirstScript();
    void ChlMenu(SDL_Window* window);
    void ClearBuild();
    void UndoButton();
    void UndoEdit();
    void SourceUndoShortcut(ImGuiID id);
    void BuildActions(SDL_Window* window);
    void FileTitle(bool hasMap);
    void PollDialog(const std::string& name);
    void SDKTools(SDL_Window* window);
    void AssistantDialog(SDL_Window* window, const Canvas& canvas);
    void StartSDK();
    void PollSDK();
    void SDKSettings(SDL_Window* window);
    void SetBuild(std::vector<std::uint8_t> bytes, const std::string& name);
    SourceTabs tabs_;
    challenge::Document& Doc() { return tabs_.Current().doc; }
    const challenge::Document& Doc() const { return Source(); }
    bool projectBuild_{}, portableProject_{};
    std::size_t requestedTab_{};
    void RefreshSource();
    bool BoundSource(std::string_view name) const;
    void Remember();
    void Restore();
    void SwitchTab(std::size_t index);
    void CloseTab(SDL_Window* window, std::size_t index);
    void TabBar(SDL_Window* window);
    void CompileLand();
    bool LocalIssue(const challenge::CompileError& issue) const;
    void VisitIssue(challenge::CompileError issue);
    sdk::Trace trace_;
    challenge::Symbols local_, shared_;
    challenge::Suggestions suggestions_;
    std::vector<challenge::CompileError> issues_;
    std::future<challenge::Symbols> symbols_;
    std::vector<std::uint8_t> output_;
    std::vector<ScriptFile> project_;
    std::future<std::string> file_;
    bool keepY_{}, followPC_{}, registers_{};
    std::size_t selected_{}, jump_{}, focusLine_{}, cursor_{}, suggestion_{};
    std::string message_, traceTitle_;
    float size_ = defaultFont, split_ = defaultSplit;
    ImFont* font_{};
    static void DrawGrip(float edge, float y, float height, bool hot, ImDrawList* draw);
    static ImFont* CodeFont();
    void FontBar();
    void Load(std::string_view raw, std::string title);
    void Save(std::filesystem::path path);
    void Poll();
    void OpenItem(SDL_Window* window, const ScriptFile& item);
    void Project(SDL_Window* window);
    void LinkOptions();
    void LinkDialog();
    void RefreshProject();
    bool canLink_{};
    std::string linkName_, linkError_;
    void FileBar(SDL_Window* window, bool hasMap);
    void Select(std::size_t index);
    std::string Target(std::size_t index) const;
    void ChooseTarget();
    void FollowCursor(std::size_t cursor);
    void Positions(Canvas& canvas, const Land& map);
    void InsertMenu(const Canvas& canvas, const Land& map);
    bool InsertAtCaret(std::string_view text, std::optional<challenge::Span> target = {});
    void Editor(float bottom);
    void RenderSource(ImGuiWindow& child, ImGuiID id, bool changed);
    void ScrollToLine(ImGuiWindow* child);
    void SourceChanged();
    void UpdateCaret(std::size_t caret, bool changed, bool selection);
    bool NavigateCompletions();
    void Completions();
    void Accept(ImGuiInputTextCallbackData& edit);
    static int EditCallback(ImGuiInputTextCallbackData* data);
    void Build();
    void ReadCode(const std::filesystem::path& path);
    void ExportCode(std::filesystem::path path);
    void BuildBar(SDL_Window* window);
    void Problems();
    void Debug();
    void DebugControls();
    void Instructions();
    void Instruction(std::size_t address, bool current);
    void Registers();
    void Status(bool standalone);
    void Jump(std::size_t line);
    void PositionLine();
    void FocusPosition(std::size_t index, bool keep, std::optional<Point> destination);
    void FollowPC();
    void SelectScript();
};
}  // namespace studio::land
