#include "editors/Commands.h"
#include "Workspace.h"
#include "CommandOutput.h"
#include "assets/Library.h"
#include <SDL3/SDL_main.h>
#include <iostream>
#include <string_view>

int main(int argc, char** argv) {
    using namespace studio;
    using namespace std::literals;
    const auto mode = argc > 1 ? std::string_view(argv[1]) : ""sv;
    if (mode == "--help" || mode == "-h") {
        AttachCommandOutput();
        std::cout << "Open BW2 Studio\n"
                     "  OpenBW2Studio [map|challenge|model|creature] [PATH]\n"
                     "  OpenBW2Studio [map|model|creature] --check PATH\n"
                     "  OpenBW2Studio model --export-obj | --import-obj ...\n"
                     "  OpenBW2Studio creature --pack MODEL NEW.bwcreature [ANIMATION ...]\n";
        return commands::Map(argc, argv);
    }
    Area area = Area::Map;
    if (mode == "model" || mode == "--model") area = Area::Model;
    else if (mode == "creature" || mode == "--creature") area = Area::Creature;
    else if (mode == "challenge" || mode == "--challenge") area = Area::Challenge;
    if (area != Area::Map || mode == "map" || mode == "--map") {
        ++argv;
        --argc;
    }
    if (argc > 1 && std::string_view(argv[1]).starts_with("--")) {
        AttachCommandOutput();
        if (area == Area::Model) return commands::Model(argc, argv);
        if (area == Area::Creature) return commands::Creature(argc, argv);
        return commands::Map(argc, argv);
    }
    if (argc > 2) {
        std::cerr << "Expected a single file or game folder. See --help.\n";
        return 1;
    }
    return OpenStudio(area, argc == 2 ? argv[1] : DefaultSource());
}
