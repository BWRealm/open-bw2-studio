#pragma once

#include "creature/Motion.h"
#include "creature/Player.h"
#include "creature/Build.h"
#include "rendering/Desktop.h"
#include "rendering/Viewport.h"

#include <future>
#include <optional>

namespace studio::creature {
class Editor {
public:
    Editor(SDL_GPUDevice* device, const std::string& source);
    ~Editor();
    void Draw(const Frame& frame);
    bool Dirty() const;

private:
    struct Collection {
        std::vector<Skin> skins;
        std::vector<Motion> banks;
        std::vector<Project> projects;
        std::vector<std::optional<Project>> saved;
        std::vector<ProjectHistory> histories;
        std::size_t start{};
        std::string warning;
    };
    SDL_GPUDevice* device_;
    Viewport view_;
    Renderer previews_;
    std::vector<std::array<SDL_GPUTexture*, 3>> icons_;
    std::future<Collection> pending_;
    Collection data_;
    std::size_t current_{};
    std::string status_;
    enum class Panel { Look, Motion, Emotions };
    Panel panel_ = Panel::Look;
    Track body_, expression_;
    std::array<char, 96> filter_{};
    bool loop_ = true, reactions_{};
    int speed_ = 2;
    Point faceOffset_{};
    enum class Operation { Save, Export, Model, Clips };
    Operation operation_{};
    std::future<std::string> destination_;
    Project saving_;
    std::size_t savingIndex_{};
    Scene exporting_;
    std::array<char, 49> installId_{};
    std::string installStatus_;
    std::size_t appendTo_{};
    bool installDone_{};
    bool start_{};
    bool palette_{};
    std::size_t staleIcon_ = std::string::npos;
    Appearance values_{};
    FurSettings strands_{};
    bool fur_ = true, head_{}, scroll_{}, madeIcon_{};
    Skin& Active() { return data_.skins[current_]; }

    Project& Design() { return data_.projects[current_]; }
    bool Custom() { return Design().species.empty(); }
    void AddProject(Project project);
    Actor Assemble(const Project& project);
    bool Replace(Project project);
    void NewDesign(SDL_Window* window);
    void ImportDialog(SDL_Window* window, bool clips);
    void ImportResult(const std::string& path);
    void SetupButton();
    void Setup();
    void Profiles();
    void ActionSlots();
    void InstallPanel();
    void RigPicker();
    void SetRig(const std::string& selected);
    void AddAnimation(SDL_Window* window);
    void ModelPanel(SDL_Window* window);
    void BuildDesign();
    void Restore(const Project& design);
    void HistoryButtons();
    void FileActions(const Frame& frame);
    void CompleteSave();
    void Settings();
    void ProjectName();
    void Colours();
    void Recolour();
    void DropIcon();
    void CustomControls();
    void DesignTools();
    void RetainEdits(Collection& next);
    static Collection Scan(const std::string& path);
    void Open(const std::string& path);
    void Poll();
    void Clear();
    void Choose(std::size_t i);
    void Aim(bool face);
    void Update(Appearance values);
    void Reset();
    void Hair();
    void FurControls();
    void Display();
    void Refresh();
    void Tick();
    void Look(const Frame& frame);
    void Animations();
    void Variants();
    void Emotions();
    void ExpressionControls();
    void Timeline();
    void Play(const Clip& clip);
    void Step(int amount);
    void Shortcuts();
    void ViewKeys();
    void Header(const Frame& frame);
    void LibraryPanel(const Frame& frame);
    void Toolbar();
    void Inspector(const Frame& frame);
    void Controls();
    void Status();
    void Empty();
    void Panes(const Frame& frame);
    SDL_GPUTexture* Preview(const Frame& frame, std::size_t index, int alignment);
    void Portraits(const Frame& frame);
};
}  // namespace studio::creature
