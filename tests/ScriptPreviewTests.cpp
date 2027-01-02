#include "challenge/Compiler.h"
#include "challenge/Recovery.h"
#include "editors/challenge/ScriptPlayback.h"

#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using namespace studio;
using namespace studio::land;

void Require(bool ok, const char* why) {
    if (!ok)
        throw std::runtime_error(why);
}

void Prepare(ScriptPlayback& playback) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    do {
        playback.Update(0);
        if (!playback.Pending())
            return;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while (std::chrono::steady_clock::now() < deadline);
    throw std::runtime_error("Preview did not prepare");
}

void RecoveredSelection(bool expansion) {
    const std::string text =
        "begin script First\r\nstart\r\nend script First\r\n"
        "begin script Lookout\r\nSpot = 0\r\nstart\r\nSpot = marker at {800,30,700}\r\n"
        "set camera position to {650,180,550}\r\nset camera focus to {Spot}\r\n"
        "move camera position to {950,150,550} time 4\r\nwait until camera ready\r\nend script Lookout\r\n";
    auto compiled = challenge::Compile(text, "Coast.txt");
    Require(compiled.errors.empty(), "Compile the example in the desktop guide");
    namespace recovery = challenge::recovery;
    auto source = recovery::Decompile(compiled.bytes, recovery::Game::BW2).source;
    if (expansion)
        source.replace(0, 15, "challenge botg 2");
    const auto saved = recovery::Recompile(source);
    auto parts = recovery::Parts(source);
    ScriptPlayback playback;
    playback.Request(source, {parts.at(1).begin, parts.at(1).end}, {});
    Prepare(playback);
    playback.Update(2);
    const auto pose = playback.Run().Frame();
    Require(playback.Active() && playback.Run().Name() == "Lookout", "Run the second recovered block");
    Require(pose.markers.size() == 1 && pose.focus.x == 800 && pose.eye.x > 650 && pose.eye.x < 950, "Marker and timed camera");
    playback.Stop();
    Require(playback.Run().Frame().markers.empty() && recovery::Recompile(source) == saved, "Leave no markers or source changes");
}

void Exercise() {
    challenge::PreviewFrame start;
    start.eye = {10, 25, 0};
    start.focus = {10, 25, 10};
    auto view = PreviewCamera(start, 2);
    Require(view && view->Project(start.focus).z > 0 && view->Project({11, 25, 10}).x > 0, "Land projection direction");
    Require(std::abs(view->sx * 2 - view->sy) < 0.001f, "Aspect ratio");
    auto vertical = start;
    vertical.eye = {10, 50, 10};
    auto top = PreviewCamera(vertical, 1);
    Require(top && top->Project({11, 25, 10}).x < 0, "Preserve the land editor's top-down orientation");
    vertical.eye = vertical.focus;
    Require(!PreviewCamera(vertical, 1), "Reject a collapsed camera");

    const std::string text =
        "begin script Intro\nstart\nend script Intro\nbegin script Sweep\nstart\n"
        "move camera position to {60,55,10} time 2\nwait 3 seconds\nend script Sweep";
    const auto caret = text.find("move camera");
    ScriptPlayback playback;
    playback.Request(text, {caret, caret}, start);
    Prepare(playback);
    Require(playback.Active() && playback.Run().Name() == "Sweep", "Play the script at the caret");
    Require(playback.UsesEditorCamera(playback.Run().Frame()), "Keep the editor projection before movement");
    playback.Update(0.5);
    const auto mid = playback.Run().Frame();
    Require(!playback.UsesEditorCamera(mid), "Use the script projection during flight");
    Require(mid.eye.x > 10 && mid.eye.x < 60, "Timed flight changes the right-side view");
    playback.Pause();
    playback.Update(1);
    Require(playback.Run().Frame().eye.x == mid.eye.x, "Pause freezes the preview");
    playback.Play();
    Require(playback.Run().Frame().eye.x == start.eye.x && !playback.Paused(), "Restart at original view");
    playback.Stop();
    Require(!playback.Active(), "Stop returns the canvas to the editor");
    playback.Request(text, {caret, caret}, start);
    playback.Stop();
    Prepare(playback);
    Require(!playback.Active(), "Ignore stale results after an edit or tab change");
    playback.Request("begin script Param(x)\nstart\nset camera focus to {x,2,3}\nend script Param", {}, start);
    Prepare(playback);
    Require(playback.NeedsInput() && !playback.Active(), "Missing arguments require a prompt");
    Require(!playback.Play({"NaN"}) && !playback.Play({"5?"}), "Reject invalid numeric input");
    Require(playback.Play({"42"}), "Accept a complete argument list");
    playback.Update(0.3);
    Require(playback.Run().Frame().focus.x == 42 && playback.Active() && !playback.Run().Playing(), "Hold the last frame until stop");
    Require(playback.Play(), "Restart with the last accepted parameters");
    playback.Update(0.3);
    Require(playback.Run().Frame().focus.x == 42, "Repeat numeric arguments");
    playback.Request(text, {0, text.size()}, start);
    Prepare(playback);
    Require(!playback.Active() && !playback.Error().empty(), "A selection spanning scripts cannot start");
    const std::string broken = "begin script Missing\nTown = 0\nstart\nwait 1 second\nTown = get town with id 0\nend script Missing";
    playback.Request(broken, {}, start);
    Prepare(playback);
    Require(playback.Active(), "Wait before reporting a missing mission object");
    playback.Update(2);
    Require(!playback.Active() && playback.Run().Line() == 5 && !playback.Error().empty(), "Explain unsupported calls and restore the editor");
}
}  // namespace

int main() {
    try {
        Exercise();
        RecoveredSelection(false);
        RecoveredSelection(true);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
