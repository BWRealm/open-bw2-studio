#include "StudioBridge.h"
#include "ScriptPane.h"
#include "rendering/Widgets.h"

#include <algorithm>

namespace studio::land {
namespace {
void CapacityHint(const challenge::CapacityReport& report, const std::string& source) {
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled)) return;
    if (!ImGui::BeginTooltip()) return;
    ImGui::TextUnformatted(source.c_str());
    ImGui::Text("CHL v%u   ·   %zu bytes", sdk::scriptVersion, report.bytes);
    ImGui::Text("%zu scripts   ·   %zu instructions", report.scripts, report.instructions);
    ImGui::Text("%zu globals   ·   %zu value records", report.globals, report.values);
    ImGui::Text("Literal pool   %zu bytes", report.literalBytes);
    ImGui::Text("Game calls   %zu   ·   %zu unresolved", sdk::CallCount(report), report.unresolvedCalls);
    if (sdk::CallCount(report)) ImGui::Text("Highest call ID   %u   ·   base limit %u", sdk::HighestCall(report), sdk::callLimit);
    if (report.mode == challenge::TraceMode::InspectionOnly)
        ImGui::TextColored(warning, "Unsupported call table. All calls stay numeric.");
    else if (report.unresolvedCalls)
        ImGui::TextColored(warning, "Trace stops on an unknown ID or argument count.");
    else ImGui::TextUnformatted("Isolated trace. Game calls return zero.");
    ImGui::TextDisabled("Task stack limit %u   ·   peak use unknown", sdk::stackLimit);
    ImGui::EndTooltip();
}

bool TraceButton(const char* label, ImGuiKey shortcut, bool enabled) {
    const bool clicked = ImGui::Button(label);
    return enabled && (clicked || ImGui::Shortcut(shortcut, ImGuiInputFlags_RouteGlobal));
}

void TraceNotice(const challenge::CapacityReport& report) {
    if (report.mode == challenge::TraceMode::InspectionOnly)
        ImGui::TextColored(warning, "Inspection only   ·   Unresolved calls %zu", report.unresolvedCalls);
    else if (report.unresolvedCalls)
        ImGui::TextColored(warning, "Unresolved calls %zu   ·   Other calls return zero", report.unresolvedCalls);
    else ImGui::TextColored(warning, "Isolated task   ·   Game calls return zero");
    Hint("No mission is running. Click an instruction to toggle its breakpoint. A child launch ends this trace.\n"
         "Hover over the script selector for file and game call details.");
}
}  // namespace

bool ScriptPane::LinkedSource() const {
    if (output_.empty()) return false;
    const auto& name = trace_.Source(trace_.Selected());
    return projectBuild_ ? BoundSource(name) : Key(name) == Key(Title());
}

void ScriptPane::FollowPC() {
    followPC_ = true;
    const auto pc = trace_.Cursor();
    if (output_.empty() || pc >= trace_.End() || pc < trace_.Start()) return;
    const auto line = trace_.Line(pc);
    if (projectBuild_) VisitIssue({line, {}, trace_.Source(trace_.Selected())});
    else if (LinkedSource()) Jump(line);
}

void ScriptPane::SelectScript() {
    const auto active = trace_.Selected();
    const auto title = traceTitle_ + "  /  " + trace_.Name(active);
    ImGui::SetNextItemWidth(-1);
    if (!ImGui::BeginCombo("##scripts", title.c_str())) {
        CapacityHint(trace_.Capacity(), trace_.Source(active));
        return;
    }
    for (std::size_t i = 0; i < trace_.ScriptCount(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        const auto caption = trace_.Name(i) + "    " + trace_.Source(i);
        if (ImGui::Selectable(caption.c_str(), i == trace_.Selected()) && i != trace_.Selected()) {
            trace_.Select(i);
            FollowPC();
        }
        if (i == trace_.Selected()) ImGui::SetItemDefaultFocus();
        ImGui::PopID();
    }
    ImGui::EndCombo();
}

void ScriptPane::DebugControls() {
    const bool enabled = !Busy() && trace_.CanStep() && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
    ImGui::BeginDisabled(!enabled);
    const bool step = TraceButton("Step", ImGuiKey_F10, enabled);
    Hint("Step one instruction  /  F10");
    ImGui::SameLine();
    const bool run = TraceButton("Run", ImGuiKey_F5, enabled);
    Hint("Run to a breakpoint, wait or the next 4,096 steps  /  F5");
    ImGui::EndDisabled();
    if (step || run) {
        if (step) trace_.Step();
        else trace_.Run();
        FollowPC();
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset")) {
        trace_.Reset();
        FollowPC();
    }
    ImGui::SameLine();
    if (Choice("Values", registers_)) registers_ = !registers_;
    ImGui::SameLine();
    ImGui::TextColored(muted, "Stack %zu/%u", trace_.Depth(), sdk::stackLimit);
    ImGui::SameLine();
    if (ImGui::SmallButton("Close")) drawer_ = Drawer::Closed;
}

void ScriptPane::Instructions() {
    const auto start = trace_.Start();
    const auto pc = trace_.Cursor();
    if (followPC_ && pc >= start && pc < trace_.End()) {
        ImGui::SetScrollY(std::max(0.f, (pc - start) * ImGui::GetTextLineHeightWithSpacing() - ImGui::GetWindowHeight() * 0.4f));
    }
    followPC_ = false;
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(trace_.End() - start));
    while (clip.Step()) {
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
            const auto address = start + i;
            Instruction(address, address == pc);
        }
    }
}

void ScriptPane::Instruction(std::size_t address, bool current) {
    const auto line = trace_.Line(address);
    const auto label = std::to_string(address) + "  L" + std::to_string(line) + "  " + trace_.InstructionText(address);
    const bool stop = trace_.HasBreakpoint(address);
    ImGui::PushStyleColor(ImGuiCol_Text, stop ? warning : current ? mint : ImGui::GetStyleColorVec4(ImGuiCol_Text));
    if (ImGui::Selectable(((stop ? "* " : "  ") + label).c_str(), current)) {
        trace_.ToggleBreakpoint(address);
        if (LinkedSource()) Jump(line);
    }
    Hint("Toggle a breakpoint here\n" + label);
    ImGui::PopStyleColor();
}

void ScriptPane::Registers() {
    const auto row = [](const std::string& key, const std::string& value) {
        ImGui::Text("%s   %s", key.c_str(), value.c_str());
    };
    ImGui::Text("PC %zu   Steps %zu   Game calls %zu   Wait %u", trace_.Cursor(), trace_.Steps(), trace_.Calls(), trace_.Wait());
    ImGui::TextColored(mint, "Stack   /   top first");
    trace_.Stack(row);
    ImGui::TextColored(mint, "Locals");
    trace_.Locals(row);
    ImGui::TextColored(mint, "Globals");
    trace_.Globals(row);
}

void ScriptPane::Debug() {
    if (trace_.ScriptCount() == 0) return;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {6, 3});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {6, 4});
    SelectScript();
    DebugControls();
    TraceNotice(trace_.Capacity());
    ImGui::TextColored(mint, "%s", trace_.Status().c_str());
    Hint(trace_.Status());
    ImGui::PushFont(font_, std::max(14.f, size_ - 2));
    if (ImGui::BeginChild("Bytecode", {-1, -29}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar)) {
        if (registers_) Registers();
        else Instructions();
    }
    ImGui::EndChild();
    ImGui::PopFont();
    ImGui::PopStyleVar(2);
}
}  // namespace studio::land
