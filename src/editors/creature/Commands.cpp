#include "StudioBridge.h"
#include "Editor.h"

#include "editors/Commands.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
using namespace studio::creature;

unsigned Changed(Skin& skin, int percent) {
    skin.Apply({percent});
    unsigned count = 0;
    for (unsigned i = 0; i < skin.vertices; ++i) {
        if (studio::sdk::SquaredLength(skin.scene.vertices[i].position - skin.rest[i].position) > 0) ++count;
    }
    return count;
}

void Inspect(const studio::Asset& file, const studio::Library& files) {
    auto skin = Load(file, files);
    const auto evil = Changed(skin, -100), good = Changed(skin, 100);
    if (Changed(skin, 0)) throw std::runtime_error("Neutral pose mismatch.");
    const auto& materials = skin.scene.materials;
    const Motion bank(file, files, skin.bones);
    const auto& clips = bank.Clips();
    const auto base = std::ranges::count_if(materials, [](const auto& m) { return m.neutral.image != nullptr; });
    std::cout << skin.scene.title << '\t' << skin.vertices << '\t' << skin.triangles << '\t' << skin.bones << '\t' << skin.strands << '\t'
              << evil << '\t' << good << '\t' << base << '\t' << std::ranges::count_if(materials, &studio::Material::HasEvil) << '\t'
              << std::ranges::count_if(materials, &studio::Material::HasGood) << '\t' << std::ranges::count_if(clips, &Clip::primary)
              << '\t' << std::ranges::count_if(clips, &Clip::expression) << '\t' << clips.size() << '\n';
    if (!bank.Issue().empty()) std::cerr << file.name << ": " << bank.Issue() << '\n';
    if (!skin.warning.empty()) std::cerr << file.name << ": " << skin.warning << '\n';
}

int TryInspect(const studio::Asset& file, const studio::Library& files) {
    try {
        Inspect(file, files);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << file.name << ": " << e.what() << '\n';
        return 1;
    }
}

bool ProjectFile(const std::string& path) {
    const auto type = studio::Key(studio::Utf8(studio::Path(path).extension()));
    return type == ".glb" || type == ".fbx" || type == ".bwcreature";
}

void PreviewSlots(const Project& design, Actor& actor) {
    const auto& bank = actor.motion;
    std::cout << design.name << " / " << actor.skin.bones << " bones / " << actor.skin.triangles << " triangles / "
              << bank.Clips().size() << " clips\n";
    for (auto action : {Action::Idle, Action::Walk, Action::Run, Action::Special}) {
        auto* clip = Resolve(design, bank, action);
        if (!clip) continue;
        actor.skin.Apply(design.values, design.fur);
        const Track preview{clip, clip->duration * 0.5f};
        bank.Pose(actor.skin, preview, {});
        std::cout << "  " << clip->label << " / " << clip->duration << " s\n";
    }
}

int Package(int argc, char** argv, bool write) {
    try {
        if (write && argc < 4) throw std::runtime_error("Use --pack MODEL NEW.bwcreature [ANIMATION ...]");
        const auto path = studio::Path(argv[2]);
        const bool saved = studio::Key(studio::Utf8(path.extension())) == ".bwcreature";
        auto design = saved ? LoadProject(path) : ImportProject(path);
        for (int i = 4; i < argc; ++i) AppendFile(design, studio::Path(argv[i]));
        studio::Library library;
        if (!design.species.empty() || !design.rig.empty()) library = studio::Library::Scan(studio::Path(studio::DefaultSource()));
        auto actor = FromLibrary(design, library);
        PreviewSlots(design, actor);
        if (write) SaveProject(design, studio::Path(argv[3]));
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

int Check(const std::string& path) {
    try {
        const auto files = studio::Library::Scan(studio::Path(path));
        auto entries = List(files);
        auto* selected = files.Find(files.preferred);
        if (selected) std::erase_if(entries, [selected](const auto* item) { return item != selected; });
        if (entries.empty()) throw std::runtime_error("No creature skins found.");
        int result = 0;
        for (auto* file : entries) result |= TryInspect(*file, files);
        return result;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
}  // namespace

int studio::commands::Creature(int argc, char** argv) {
    if (std::string_view(argv[1]) == "--pack") return Package(argc, argv, true);
    if (argc == 3 && std::string_view(argv[1]) == "--check") return ProjectFile(argv[2]) ? Package(argc, argv, false) : Check(argv[2]);
    std::cerr << "Use creature --check PATH or --pack MODEL NEW.bwcreature [ANIMATION ...].\n";
    return 1;
}
