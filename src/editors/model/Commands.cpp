#include "Editor.h"
#include "model/Exchange.h"

#include "editors/Commands.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
bool Inspect(const studio::Library& library, const studio::Asset& file) {
    try {
        auto scene = studio::LoadBwm(file, &library);
        auto textured = std::count_if(scene.materials.begin(), scene.materials.end(), [](const auto& m) { return m.source.image != nullptr; });
        auto named = std::count_if(scene.materials.begin(), scene.materials.end(), [](const auto& m) { return !m.source.name.empty(); });
        const auto evil = std::ranges::count_if(scene.materials, &studio::Material::HasEvil);
        const auto good = std::ranges::count_if(scene.materials, &studio::Material::HasGood);
        std::cout << file.name << '\t' << scene.vertices.size() << '\t' << scene.indices.size() / 3 << '\t' << textured << '\t' << named
                  << '\t' << evil << '\t' << good << '\n';
        return true;
    } catch (const std::exception& error) {
        std::cerr << file.name << ": " << error.what() << '\n';
        return false;
    }
}

std::vector<const studio::Asset*> Candidates(const studio::Library& library) {
    auto files = library.List(".bwm");
    if (!library.preferred.empty()) {
        const auto* requested = library.Find(library.preferred);
        std::erase_if(files, [requested](const auto* file) { return file != requested; });
    }
    return files;
}

int Check(const std::string& path) {
    try {
        const auto library = studio::Library::Scan(studio::Path(path));
        const auto files = Candidates(library);
        unsigned errors = 0;
        for (const auto* file : files) {
            if (!Inspect(library, *file)) ++errors;
        }
        const auto total = files.size();
        for (const auto& warning : library.warnings) std::cerr << warning << '\n';
        std::cout << total - errors << "/" << total << " BWM\n";
        return files.empty() || errors || !library.warnings.empty() ? 1 : 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
int Exchange(int argc, char** argv, bool writingBwm) {
    try {
        const int required = writingBwm ? 5 : 4;
        const bool keep = writingBwm && argc > required && std::string_view(argv[argc - 1]) == "--keep-normals";
        if (keep) --argc;
        if (argc != required && argc != required + 1)
            throw std::runtime_error("Use --export-obj INPUT.bwm NEW.obj [LOD] or --import-obj INPUT.bwm EDITED.obj NEW.bwm [LOD] [--keep-normals].");
        const auto library = studio::Library::Scan(studio::Path(argv[2]));
        const auto* file = library.Find(library.preferred);
        if (!file) throw std::runtime_error("Select one source BWM.");
        const auto scene = studio::LoadBwm(*file, &library);
        const auto level = argc == required ? scene.levels.front() : static_cast<unsigned>(std::stoul(argv[required]));
        if (writingBwm) {
            const auto mode = keep ? studio::ObjNormals::Keep : studio::ObjNormals::Import;
            studio::SaveBwmCopy(*file, studio::ImportObj(scene, level, studio::Path(argv[3]), mode), studio::Path(argv[4]));
        } else studio::ExportObj(scene, level, 0, studio::Path(argv[3]));
        std::cout << "Wrote " << argv[required - 1] << " (LOD " << level << ")\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
}  // namespace

int studio::commands::Model(int argc, char** argv) {
    const auto cmd = std::string_view(argv[1]);
    if (cmd == "--export-obj" || cmd == "--import-obj") return Exchange(argc, argv, cmd == "--import-obj");
    if (cmd == "--check" && argc == 3) return Check(argv[2]);
    std::cerr << "Use model --check PATH, --import-obj or --export-obj.\n";
    return 1;
}
