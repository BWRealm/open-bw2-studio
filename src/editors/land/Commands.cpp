#include "StudioBridge.h"
#include "Number.h"
#if __has_include("challenge/Recovery.h")
#include "challenge/Recovery.h"
#endif
#include "MapEditor.h"
#include "assets/Output.h"
#include "land/Heightmap.h"
#include "land/NewLand.h"
#include "land/SourceTabs.h"
#include "rendering/Desktop.h"
#include "editors/Commands.h"

#include <algorithm>
#include <charconv>
#include <iostream>

namespace {
bool Inspect(const studio::land::Catalog& catalog, const studio::land::Entry& entry) {
    using namespace studio::land;
    try {
        const auto land = Load(catalog, entry);
        const auto buildings = std::ranges::count_if(land.objects, [](const auto& p) { return p.loaded && p.layer == Layer::Buildings; });
        std::cout << entry.title << '\t' << entry.region << '\t' << land.placed << '\t' << land.objects.size() << '\t'
                  << buildings << '\t' << land.counts[Index(Layer::Buildings)] << '\t' << land.counts[Index(Layer::Roads)]
                  << '\t' << land.offMap << '\t' << land.missingTiles << std::endl;
        for (const auto& warning : land.warnings) std::cerr << entry.title << ": " << warning << '\n';
    } catch (const std::exception& ex) {
        std::cerr << entry.title << ": " << ex.what() << '\n';
        return false;
    }
    return true;
}

int Check(const std::string& path) {
    using namespace studio::land;
    try {
        const auto catalog = Catalog::OpenProject(studio::Path(path), nullptr, studio::Path(studio::DefaultSource()));
        unsigned failures = 0;
        for (std::size_t i = 0; i < catalog.maps.size(); ++i) {
            if (catalog.single && i != catalog.start) continue;
            const auto& entry = catalog.maps[i];
            if (!Inspect(catalog, entry)) ++failures;
        }
        return failures ? 1 : 0;
    } catch (const std::exception& ex) {
        std::cerr << ex.what() << '\n';
        return 1;
    }
}

void WriteExchange(std::string_view command, const char* source, const char* input, const std::filesystem::path& output) {
    using namespace studio;
    const bool png = command.ends_with("-png");
    const auto terrain = Asset("", Path(source), Bytes()).Read();
    const auto extension = input ? ".ter" : png ? ".png" : ".raw";
    if (Key(Utf8(output.extension())) != extension) throw std::runtime_error("Incorrect output extension.");
    if (input) {
        const auto file = Asset("", Path(input), Bytes()).Read();
        if (png) WriteNewFile(output, land::ImportRaw(terrain.data, land::DecodeHeightPng(file.data)));
        else WriteNewFile(output, land::ImportRaw(terrain.data, file.data));
        std::cerr << "Terrain only. Review navigation, shadows and coastlines before use.\n";
    } else {
        land::Ground ground;
        if (!sdk::ReadTerrain(ground, terrain.data)) throw std::runtime_error("Cannot read terrain.");
        const auto raw = land::ExportRaw(ground);
        if (png) WriteNewFile(output, land::EncodeHeightPng(raw));
        else WriteNewFile(output, raw);
    }
}

int Exchange(int argc, char** argv) {
    using namespace studio;
    const std::string_view command = argv[1];
    const bool importing = command.starts_with("--import-");
    if (argc != (importing ? 5 : 4)) {
        const auto type = command.ends_with("-png") ? "png" : "raw";
        std::cerr << "Use " << command << " source.ter " << (importing ? "input." : "output.") << type << (importing ? " output.ter\n" : "\n");
        return 1;
    }
    try {
        WriteExchange(command, argv[2], importing ? argv[3] : nullptr, Path(argv[argc - 1]));
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << ex.what() << '\n';
        return 1;
    }
}

studio::challenge::CompileResult CompileSource(const std::filesystem::path& source, bool project) {
    using namespace studio;
    const auto type = Key(Utf8(source.extension()));
    if (project) {
        if (type != ".bwe" && type != ".ter") throw std::runtime_error("Choose a specific BWE or TER file for the project.");
        const auto catalog = land::Catalog::Scan(source);
        const auto files = land::ChallengeFiles(catalog.files, catalog.maps.at(catalog.start));
        return challenge::CompileProject(land::ProjectInputs(files, {}));
    }
#if __has_include("challenge/Recovery.h")
    if (type != ".txt" && type != ".challenge") throw std::runtime_error("Choose a TXT or .challenge source file.");
#else
    if (type != ".txt") throw std::runtime_error("Choose a TXT source file.");
#endif
    challenge::Document doc;
    doc.Load(land::ReadSource(Asset{"", source, {}}));
    return challenge::Compile(doc.text, Utf8(source.filename()));
}

int CompileFile(const std::filesystem::path& source, const std::filesystem::path& output, bool project) {
    using namespace studio;
    if (Key(Utf8(output.extension())) != ".chl") throw std::runtime_error("Choose a new .chl output file.");
    const auto build = CompileSource(source, project);
    for (const auto& issue : build.errors) {
        const auto file = project && !issue.filename.empty() ? issue.filename : Utf8(source);
        std::cerr << file << ':' << issue.line << ": " << issue.message << '\n';
    }
    if (!build.errors.empty()) return 1;
    sdk::Trace trace;
    trace.Load(build.bytes);
    WriteNewFile(output, build.bytes);
    const auto count = trace.ScriptCount();
    std::cout << build.bytes.size() << " bytes, " << count << (count == 1 ? " script\n" : " scripts\n");
    return 0;
}

float Metres(std::string_view value) {
    float metres{};
    if (!studio::ParseNumber(value, metres)) throw std::runtime_error("Expected a level in metres.");
    return metres;
}

#if __has_include("challenge/Recovery.h")
int DecompileFile(int argc, char** argv) {
    using namespace studio;
    namespace recovery = challenge::recovery;
    if (argc != 5 || (std::string_view(argv[2]) != "bw2" && std::string_view(argv[2]) != "botg"))
        throw std::runtime_error("Use --decompile bw2|botg input.chl output.challenge");
    const auto source = Path(argv[3]), output = Path(argv[4]);
    const bool folder = std::string_view(argv[1]) == "--decompile-folder";
    if (Key(Utf8(source.extension())) != ".chl" || (!folder && Key(Utf8(output.extension())) != ".challenge"))
        throw std::runtime_error("Choose a CHL file and a new .challenge output file.");
    const auto file = Asset{"", source, {}}.Read();
    const auto game = std::string_view(argv[2]) == "bw2" ? recovery::Game::BW2 : recovery::Game::BotG;
    const auto project = recovery::Decompile(file.data, game, recovery::LoadDialogueTable(source));
    if (folder) recovery::ExportFolder(output, project.source);
    else WriteNewFile(output, {reinterpret_cast<const std::uint8_t*>(project.source.data()), project.source.size()});
    std::cout << project.scripts << (project.scripts == 1 ? " script, " : " scripts, ") << project.instructions << " instructions verified\n";
    return 0;
}
#endif

int Author(int argc, char** argv) {
    using namespace studio;
    try {
#if __has_include("challenge/Recovery.h")
        const std::string_view action = argv[1];
        if (action == "--decompile" || action == "--decompile-folder") return DecompileFile(argc, argv);
        if (action == "--compile-folder") {
            if (argc != 4 || Key(Utf8(Path(argv[3]).extension())) != ".chl")
                throw std::runtime_error("Use --compile-folder source_folder output.chl");
            const auto text = challenge::recovery::ImportFolder(Path(argv[2]));
            const auto bytes = challenge::recovery::Recompile(text);
            WriteNewFile(Path(argv[3]), bytes);
            const auto count = challenge::recovery::Parts(text).size();
            std::cout << bytes.size() << " bytes, " << count << (count == 1 ? " script\n" : " scripts\n");
            return 0;
        }
#endif
        const bool project = std::string_view(argv[1]) == "--compile-project";
        if (project || std::string_view(argv[1]) == "--compile") {
            if (argc != 4) throw std::runtime_error("Use --compile source.txt output.chl or --compile-project scene.bwe output.chl");
            return CompileFile(Path(argv[2]), Path(argv[3]), project);
        }
        const bool empty = argc == 7 && std::string_view(argv[6]) == "--empty";
        if (argc != 6 && !empty) throw std::runtime_error("Use --new-land parent_folder name ground_metres water_metres [--empty]");
        const auto layout = empty ? land::LandTemplate::Empty : land::LandTemplate::Starter;
        std::cout << Utf8(land::CreateLand(Path(argv[2]), argv[3], Metres(argv[4]), Metres(argv[5]), layout)) << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

int Command(std::string_view command, int argc, char** argv) {
    if (command == "--check" && argc == 3) return Check(argv[2]);
    if (command == "--export-raw" || command == "--import-raw" || command == "--export-png" || command == "--import-png") return Exchange(argc, argv);
#if __has_include("challenge/Recovery.h")
    if (command == "--decompile" || command == "--decompile-folder" || command == "--compile-folder") return Author(argc, argv);
#endif
    if (command == "--compile" || command == "--compile-project" || command == "--new-land") return Author(argc, argv);
    std::cerr << "Use OpenBW2Studio [map|challenge] [map or installation]\n"
                 "  --check map_or_folder\n"
                 "  --new-land parent_folder name ground_metres water_metres [--empty]\n"
#if __has_include("challenge/Recovery.h")
                 "  --decompile bw2|botg input.chl output.challenge\n"
                 "  --compile input.challenge output.chl\n"
                 "  --decompile-folder bw2|botg input.chl new_folder\n"
                 "  --compile-folder source_folder output.chl\n"
#endif
                 "  --compile source.txt output.chl\n"
                 "  --compile-project scene.bwe output.chl\n"
                 "  --export-png source.ter output.png   | --export-raw source.ter output.raw\n"
                 "  --import-png source.ter input.png output.ter   | --import-raw source.ter input.raw output.ter\n";
    return command == "--help" ? 0 : 1;
}
}  // namespace

int studio::commands::Map(int argc, char** argv) {
    return Command(argv[1], argc, argv);
}
