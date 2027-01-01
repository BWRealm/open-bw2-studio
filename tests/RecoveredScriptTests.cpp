#include "editors/challenge/ScriptPane.h"

#include <assets/Output.h>
#include <challenge/Compiler.h>
#include <challenge/Recovery.h>
#include <challenge/SDK.h>
#include <imgui.h>

#include <cstdio>
#include <filesystem>
#include <stdexcept>

namespace {
using namespace studio;
namespace recovery = challenge::recovery;
namespace fs = std::filesystem;

void Check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void Open(bool expansion, bool onlyEmpty) {
    std::vector<challenge::SDKSource> files{{"Setup.txt", "begin script Setup\nstart\nend script Setup\n"}};
    if (!onlyEmpty) {
        files.push_back({"Storm.txt", "begin script Storm\nstart\nset camera focus to {100, 20, 300}\nwait 4 seconds\nend script Storm\n"});
    }
    const auto image = challenge::CompileProject(files);
    Check(image.errors.empty(), "Cannot compile fixture");
    auto source = recovery::Decompile(image.bytes, recovery::Game::BW2).source;
    if (expansion) source.replace(0, 15, "challenge botg 2");
    const auto bytes = recovery::Recompile(source);
    if (expansion && !onlyEmpty) Check(image.bytes != bytes, "Expected a profile-specific camera command");

    const auto file = fs::current_path() / "Synthetic island.chl";
    WriteNewFile(file, bytes);
    land::ScriptPane pane;
    pane.RecoverFile(file, expansion);
    fs::remove(file);
    const auto view = pane.VisibleSource();
    Check(pane.Source().text.find("begin script Setup") != std::string::npos, "An empty script disappeared from the project");
    if (onlyEmpty) {
        Check(view.starts_with("begin script Setup"), "An empty project must still open for editing");
    } else {
        Check(view.starts_with("begin script Storm") && view.find("wait 4 seconds") != view.npos, "Open CHL must reveal executable code first");
    }
    Check(recovery::Recompile(pane.Source().text) == bytes, "Browsing changed the rebuilt CHL");
}
}  // namespace

int main() {
    ImGui::CreateContext();
    try {
        Open(true, false);
        Open(true, true);
        Open(false, false);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        ImGui::DestroyContext();
        return 1;
    }
    ImGui::DestroyContext();
}
