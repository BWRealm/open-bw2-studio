#pragma once

#include "assets/Library.h"
#include "ArchivePanel.h"
#include "PointsPanel.h"
#include "rendering/Desktop.h"
#include "rendering/Viewport.h"

#include <array>
#include <future>
#include <map>

namespace studio {

class Editor {
public:
    Editor(SDL_GPUDevice* device, const std::string& source);
    ~Editor();
    void Draw(const Frame& frame);
    bool Dirty() const { return dirty_; }

private:
    void Open(const std::string& path);
    void Poll();
    void Filter();
    void Set(int index);
    void Header(const Frame& frame);
    void Browser(const Frame& frame);
    void Controls();
    void Alignment();
    void SetAlignment(int percent);
    void TextureDetails(const Material& material);
    void Inspector();
    void Parts();
    void PartDetails();
    void Generate(int index, const Frame& frame);
    void Toolbar();
    void PreviewRow(int index, const Frame& frame);
    void ChangeLevel(unsigned level);
    void Shortcuts(const Frame& frame);
    void CycleModels();
    void ClearPreviews();
    void Files(const Frame& frame);
    void Blender(SDL_Window* window);
    void PollEdit();
    void Import(const std::string& source);
    void Save(SDL_Window* window);
    void Confirm();
    void Edited();
    void Details();
    void Transform();
    void ResetTransform();
    void ApplyTransform();

    enum class Action { Import, Export, Save };
    enum class Tab { Parts, Transform, Points };
    struct Adjustment {
        int part = -2;
        std::vector<Vertex> before;
        std::array<float, 3> move{};
        float scale = 1;
        float turn{};
    };
    Adjustment adjustment_;
    ArchivePanel archives_;
    PointsPanel points_;
    Tab tab_ = Tab::Parts;
    Action action_{};
    std::future<std::string> dialog_;
    std::string lastCopy_, notice_, openAfterDiscard_;
    int switchAfterDiscard_ = -1;
    bool dirty_{};
    bool keepNormals_{};

    SDL_GPUDevice* device_;
    Viewport view_;
    Renderer thumb_;
    std::map<int, SDL_GPUTexture*> previews_;
    bool generated_{};
    Library library_;
    std::future<Library> pending_;
    std::vector<const Asset*> files_;
    std::vector<int> filtered_;
    Scene scene_;
    int current_ = -1;
    AlignmentFiles siblings_;
    std::string error_;
    char search_[192]{};
    bool scrollToFile_{};
};
}  // namespace studio
