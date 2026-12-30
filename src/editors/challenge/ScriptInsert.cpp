#include "StudioBridge.h"
#include "ScriptPane.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <cmath>

namespace studio::land {
namespace {
using challenge::Document;
using challenge::Span;
using Text = std::string_view;

struct ScriptBody {
    Text name;
    std::size_t declaration{}, first{}, end{};
};

std::size_t LineStart(const Document& doc, std::size_t offset) {
    return *std::prev(std::upper_bound(doc.lines.begin(), doc.lines.end(), offset));
}

Text Word(const Document& doc, const challenge::Token& token) {
    return Text(doc.text).substr(token.begin, token.end - token.begin);
}

// Ignore commented examples and strings. A caret above the first script targets that script.
// An unfinished declaration never consumes the body of the next script.
ScriptBody ScriptAt(const Document& doc, std::size_t cursor) {
    const auto& tokens = doc.source.tokens;
    ScriptBody body;
    for (std::size_t i = 0; i + 1 < tokens.size(); ++i) {
        const auto& token = tokens[i];
        if (token.kind != challenge::TokenKind::Keyword) continue;
        const auto word = Key(Word(doc, token));
        if (word == "start" && !body.name.empty()) {
            body.declaration = LineStart(doc, token.begin);
            body.first = LineStart(doc, tokens[i + 1].begin);
        } else if (word == "begin" && i + 2 < tokens.size() && Key(Word(doc, tokens[i + 1])) == "script") {
            body = ScriptBody(Word(doc, tokens[i + 2]));
        } else if (word == "end" && Key(Word(doc, tokens[i + 1])) == "script" && body.first) {
            body.end = LineStart(doc, token.begin);
            if (cursor < doc.text.find('\n', token.end)) return body;
            body = ScriptBody();
        }
    }
    return {};
}

std::string NewName(Text stem, const challenge::Symbols& local, const challenge::Symbols& project) {
    std::string name(stem);
    for (std::size_t suffix = 2; local.contains(name) || project.contains(name); ++suffix) name = std::string(stem) + std::to_string(suffix);
    return name;
}

bool ValidPin(Point p) {
    constexpr float edge = sdk::gridStep * sdk::lastVertex;
    return p.x >= 0 && p.x < edge && p.z >= 0 && p.z < edge && std::isfinite(p.y);
}

struct Insertion {
    std::string text;
    std::optional<Span> target;
};

Insertion AddLines(const Document& doc, std::size_t at, const std::string& code) {
    const auto indentEnd = doc.text.find_first_not_of(" \t", at);
    const auto indent = indentEnd == at || indentEnd == Text::npos ? "    " : doc.text.substr(at, indentEnd - at);
    std::string lines;
    for (std::size_t i = 0; i < code.size();) {
        const auto end = code.find('\n', i);
        lines += indent + code.substr(i, end - i) + "\n";
        if (end == Text::npos) break;
        i = end + 1;
    }
    return {std::move(lines), Span{at, at}};
}

// Insert statements above the current line, never into an expression or over a selected block.
Insertion BodyMenu(const Document& doc, ScriptBody body, std::size_t cursor, const std::string& marker, const std::string& xyz) {
    if (body.name.empty()) return {};
    ImGui::SeparatorText(std::string(body.name).c_str());
    if (ImGui::MenuItem("Declare marker", marker.c_str()))
        return AddLines(doc, body.declaration, marker + " = marker at " + xyz);
    Hint("Declare a local marker before start. Rename the generated variable as needed.");
    const auto line = std::clamp(LineStart(doc, cursor), body.first, body.end);
    if (ImGui::MenuItem("Set camera focus")) return AddLines(doc, line, "set camera focus to " + xyz);
    if (ImGui::MenuItem("Pan to pin", "2 seconds"))
        return AddLines(doc, line, "move camera focus to " + xyz + " time 2\nwait until camera ready");
    if (ImGui::MenuItem("Wait for hand near pin", "12 m"))
        return AddLines(doc, line, "wait until " + xyz + " near hand position radius 12");
    return {};
}

// Copy the orbit camera's world-space
// eye, then aim at the pin. This deliberately changes focus if the pin is off-centre.
std::string Intro(const std::string& name, const std::string& eye, const std::string& focus) {
    return "run script " + name + "\n\nbegin script " + name +
           "\nstart\n    begin cinema\n        set camera position to " + eye +
           "\n        set camera focus to " + focus +
           "\n        wait 2 seconds\n    end cinema\nend script " + name + "\n";
}

Insertion Templates(const Document& doc, const std::string& name, const std::string& eye, const std::string& focus) {
    ImGui::SeparatorText("Append script");
    const auto size = doc.text.size();
    const std::string gap = !size ? "" : doc.text.back() == '\n' ? "\n" : "\n\n";
    if (ImGui::MenuItem("Camera intro", "Auto-run", false, !focus.empty())) return {gap + Intro(name, eye, focus), Span(size, size)};
    Hint("Start a two-second cinema at the map camera, looking at the pin. Adds run script to this file.");
    if (ImGui::MenuItem("Empty script")) {
        const auto blank = "begin script " + name + "\nstart\n    wait 1 second\nend script " + name + "\n";
        return {gap + blank, Span(size, size)};
    }
    Hint("Add a script with a one-second wait. Call it with run script when ready.");
    return {};
}
}  // namespace

bool ScriptPane::InsertAtCaret(std::string_view text, std::optional<Span> target) {
    if (Busy() || text.empty()) return false;
    const auto range = target.value_or(selection_.begin < selection_.end ? selection_ : Span{cursor_, cursor_});
    if (range.begin > range.end || range.end > Doc().text.size()) return false;
    if (Text(Doc().text).substr(range.begin, range.end - range.begin) == text) return false;
    try {
        Doc().Replace(range, text);
    } catch (const std::exception& error) {
        message_ = error.what();
        return false;
    }
    SourceChanged();
    cursor_ = range.begin + text.size();
    locate_ = Span{cursor_, cursor_};
    const auto& positions = Doc().source.positions;
    const auto next = std::ranges::lower_bound(positions, range.begin, {}, &challenge::Position::end);
    Select(next == positions.end() ? 0 : static_cast<std::size_t>(next - positions.begin()));
    Jump(std::upper_bound(Doc().lines.begin(), Doc().lines.end(), cursor_) - Doc().lines.begin());
    drawer_ = Drawer::Closed;
    return true;
}

bool ScriptPane::InsertPin(Point pin, bool height) {
    if (!ValidPin(pin)) return false;
    return InsertAtCaret(ChallengePosition(pin, height));
}

void ScriptPane::InsertMenu(const Canvas& canvas, const Land& map) {
    if (ImGui::Button("Insert...")) ImGui::OpenPopup("##insertSource");
    Hint("Insert a map coordinate, a marker, a camera command or a script. Works offline.");
    if (!ImGui::BeginPopup("##insertSource")) return;
    const auto valid = canvas.pin && ValidPin(*canvas.pin);
    std::string xyz, xz;
    if (valid) {
        xyz = ChallengePosition(*canvas.pin, true);
        xz = ChallengePosition(*canvas.pin, false);
    }
    const auto body = ScriptAt(Doc(), cursor_);
    Insertion edit;
    ImGui::BeginDisabled(Busy());
    if (!valid) ImGui::TextDisabled("Shift + click the map to set a pin.");
    ImGui::BeginDisabled(!valid);
    ImGui::SeparatorText(selection_.begin < selection_.end ? "Replace selection" : "At caret");
    if (ImGui::MenuItem("Insert XZ", xz.c_str())) edit.text = xz;
    if (ImGui::MenuItem("Insert XYZ", xyz.c_str())) edit.text = xyz;
    if (ImGui::MenuItem("Marker expression", "marker at {X, Y, Z}")) edit.text = "marker at " + xyz;
    const auto statement = BodyMenu(Doc(), body, cursor_, NewName("LandMarker", local_, shared_), xyz);
    ImGui::EndDisabled();
    const auto eye = ChallengePosition(canvas.CameraEye(map), true);
    const auto script = Templates(Doc(), NewName("LandEvent", local_, shared_), eye, xyz);
    ImGui::EndDisabled();
    ImGui::EndPopup();
    if (!statement.text.empty()) InsertAtCaret(statement.text, statement.target);
    else if (!script.text.empty()) InsertAtCaret(script.text, script.target);
    else InsertAtCaret(edit.text);
}
}  // namespace studio::land
