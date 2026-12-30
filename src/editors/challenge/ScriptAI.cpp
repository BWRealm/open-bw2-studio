#include "ScriptAI.h"
#include "assets/Dialog.h"
#include "assets/Library.h"
#include "rendering/Widgets.h"

#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <chrono>

namespace studio::land {
namespace {
using namespace challenge;
using Action = AssistantAction;
constexpr SDL_DialogFileFilter cli{"CLI executable", "*"};

// ImGui only handles plain and Ctrl+Enter in multiline inputs. Use its editing buffer for Shift+Enter.
int PromptKeys(ImGuiInputTextCallbackData* data) {
    if (!ImGui::GetIO().KeyShift) return 0;
    if (!ImGui::IsKeyPressed(ImGuiKey_Enter, false) && !ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) return 0;
    const auto start = std::min(data->SelectionStart, data->SelectionEnd);
    if (data->HasSelection()) data->DeleteChars(start, std::abs(data->SelectionEnd - data->SelectionStart));
    data->InsertChars(data->CursorPos, "\n");
    return 0;
}
}  // namespace

void ScriptAI::Pick(Provider provider) {
    if (provider == provider_ && Current().discovered) return;
    provider_ = provider;
    auto& state = Current();
    if (!state.discovered) state.binary = client_.find(provider);
    state.discovered = true;
    focusPrompt_ = true;
    message_.clear();
}

void ScriptAI::Start(Action action, std::string prompt) {
    cancel_ = false;
    action_ = action;
    message_ = action == Action::Login ? "Finish in your browser. If it does not open, stop and sign in via your terminal."
                                       : "Waiting for the local CLI...";
    AssistantRequest task{provider_, action, Current().binary, std::move(prompt)};
    job_ = std::async(std::launch::async, client_.run, std::move(task), std::cref(cancel_));
}

void ScriptAI::Poll() {
    using namespace std::chrono_literals;
    if (check_.valid() && check_.wait_for(0s) == std::future_status::ready) {
        const auto issues = check_.get();
        message_ = issues.empty() ? "Local check passed. The current file builds with this draft."
                                  : "Local check, file line " + std::to_string(issues.front().line) + " - " + issues.front().message;
    }
    if (picker_.valid() && picker_.wait_for(0s) == std::future_status::ready) {
        const auto path = picker_.get();
        if (!path.empty()) {
            Current().binary = Path(path);
            Current().verified = false;
            message_.clear();
        }
    }
    if (!job_.valid() || job_.wait_for(0s) != std::future_status::ready) return;
    Receive(job_.get());
}

void ScriptAI::Receive(const AssistantResult& result) {
    // Stop may land between the CLI returning and this frame consuming its answer.
    const bool stopped = cancel_.load() || result.cancelled;
    const bool received = result.success && !stopped;
    message_ = stopped ? "Cancelled." : result.message;
    if (!stopped) Current().verified = received;
    if (received) focusPrompt_ = true;
    if (action_ != Action::Generate) return;
    if (received && proposal_) {
        proposal_->Receive(result.text);
        request_.clear();
        message_ = proposal_->CompletedEndName() ? "Studio added the missing script name after end script. Check the draft before applying."
                                                : "Review the draft. Apply it to the open buffer or write a follow-up to refine it.";
    } else if (!Previewing()) proposal_.reset();
}

void ScriptAI::SignIn() {
    if (!ImGui::BeginPopupModal("Sign in with the CLI", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextUnformatted("Continue with your account in the provider's browser flow?");
    ImGui::TextUnformatted("This can replace an existing sign-in for the chosen CLI.");
    ImGui::TextDisabled("Studio never asks for a password, token or API key.");
    ImGui::TextUnformatted(Utf8(Current().binary).c_str());
    if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
    ImGui::SameLine();
    if (ImGui::Button("Continue to sign in")) {
        ImGui::CloseCurrentPopup();
        Start(Action::Login);
    }
    ImGui::EndPopup();
}

void ScriptAI::Connection(SDL_Window* window) {
    if (!Current().discovered) Pick(provider_);
    if (Choice("ChatGPT / Codex", provider_ == Provider::Codex)) Pick(Provider::Codex);
    ImGui::SameLine();
    if (Choice("Claude Code", provider_ == Provider::Claude)) Pick(Provider::Claude);
    ImGui::SameLine();
    if (ImGui::Button("Choose CLI...")) picker_ = studio::Dialog::Open(window, cli);
    ImGui::SameLine();
    ImGui::BeginDisabled(Current().binary.empty());
    if (ImGui::Button("Check login")) Start(Action::Status);
    ImGui::SameLine();
    if (ImGui::Button(Current().verified ? "Switch account..." : "Sign in...")) ImGui::OpenPopup("Sign in with the CLI");
    ImGui::EndDisabled();
    SignIn();
    if (Current().binary.empty()) ImGui::TextColored(warning, "Select the installed provider CLI to connect.");
    else {
        const auto text = Utf8(Current().binary);
        const auto prefix = Current().verified ? "Connected   /   " : "CLI   /   ";
        const float w = ImGui::GetContentRegionAvail().x;
        RowText(ImGui::GetCursorScreenPos(), w, prefix + text, Current().verified ? mint : muted, 14);
        ImGui::Dummy({w, 16});
        Hint(text);
    }
}

void ScriptAI::Scope(const Document& source, Span selection) {
    if (ImGui::RadioButton("Insert at cursor", scope_ == EditScope::Insert)) scope_ = EditScope::Insert;
    ImGui::SameLine();
    const bool selectable = selection.end > selection.begin && selection.end <= source.text.size();
    ImGui::BeginDisabled(!selectable);
    if (ImGui::RadioButton("Replace selection", scope_ == EditScope::Selection)) scope_ = EditScope::Selection;
    if (!selectable && scope_ == EditScope::Selection) scope_ = EditScope::Insert;
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::RadioButton("Revise entire file", scope_ == EditScope::Document)) scope_ = EditScope::Document;
    const auto size = scope_ == EditScope::Insert ? 0 : scope_ == EditScope::Selection ? selection.end - selection.begin : source.text.size();
    ImGui::TextColored(size ? warning : muted, "Sends your request, CHL syntax guidance and %zu source bytes to the chosen provider.", size);
}

void ScriptAI::Generate(const Document& source, std::size_t cursor, Span selection) {
    try {
        if (!Previewing()) proposal_.emplace(source, scope_, cursor, selection);
        Start(Action::Generate, proposal_->Prompt(request_));
    } catch (const std::exception& error) {
        if (!Previewing()) proposal_.reset();
        message_ = error.what();
    }
}

bool ScriptAI::Prompt(const Document& source, Span selection, std::string_view pin) {
    if (Previewing()) {
        ImGui::TextColored(mint, "Refine the proposed code");
        ImGui::TextColored(warning, "Sends the new request, syntax guidance and %zu draft bytes. No extra source.", proposal_->Preview().size());
    } else Scope(source, selection);
    ImGui::TextDisabled("Enter to send    Shift+Enter for a new line    |    Plan limits and paid extra usage may apply.");
    constexpr auto flags = ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CtrlEnterForNewLine | ImGuiInputTextFlags_CallbackAlways;
    if (std::exchange(focusPrompt_, false) || ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool send = ImGui::InputTextMultiline("##instruction", &request_, {-1, 84}, flags, PromptKeys);
    if (pin.empty()) return send;
    if (ImGui::SmallButton("Add pin to request")) {
        if (!request_.empty() && request_.back() != ' ') request_ += ' ';
        request_ += pin;
        focusPrompt_ = true;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%.*s", static_cast<int>(pin.size()), pin.data());
    return send;
}

void ScriptAI::Send(const Document& source, std::size_t cursor, Span selection, std::string_view pin) {
    const bool enter = Prompt(source, selection, pin);
    const bool canSend = !Active() && !Current().binary.empty() && request_.find_first_not_of(" \t\r\n") != std::string::npos;
    ImGui::BeginDisabled(!canSend);
    ImGui::PushStyleColor(ImGuiCol_Button, mint);
    ImGui::PushStyleColor(ImGuiCol_Text, ink);
    const bool clicked = ImGui::Button(Previewing() ? "Refine draft" : "Send request", {125, 30});
    ImGui::PopStyleColor(2);
    if ((clicked || enter) && canSend) Generate(source, cursor, selection);
    ImGui::EndDisabled();
}

bool ScriptAI::Body(SDL_Window* window, Document& source, std::size_t cursor, Span selection, ImFont* font, std::string_view pin) {
    if (edit_) {
        EditDraft(font);
        return false;
    }
    ImGui::BeginDisabled(Active());
    const bool preview = Previewing();
    ImGui::BeginDisabled(preview);
    Connection(window);
    ImGui::EndDisabled();
    ImGui::Separator();
    Send(source, cursor, selection, pin);
    const bool apply = ReviewActions(preview);
    if (Previewing()) DraftControls(source);
    ImGui::EndDisabled();
    if (job_.valid()) {
        ImGui::SameLine();
        if (ImGui::Button("Stop")) cancel_ = true;
    }
    ImGui::TextWrapped("%s", message_.empty() ? "Send uses the existing CLI session. Your file only changes when you apply a draft." : message_.c_str());
    if (Previewing()) Review(font);
    else Starters();
    return apply;
}

bool ScriptAI::ReviewActions(bool preview) {
    bool apply = false;
    if (preview) {
        ImGui::SameLine();
        apply = ImGui::Button("Apply to editor");
        ImGui::SameLine();
        if (ImGui::Button("Discard proposal")) {
            proposal_.reset();
            message_.clear();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Close") || (!Active() && ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape))) {
        proposal_.reset();
        message_.clear();
        scope_ = EditScope::Insert;
        ImGui::CloseCurrentPopup();
    }
    return apply;
}

void ScriptAI::DraftControls(const Document& source) {
    if (ImGui::SmallButton("Edit draft")) {
        edit_ = proposal_->Preview();
        message_.clear();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Check locally")) {
        try {
            check_ = std::async(std::launch::async, &Proposal::Check, *proposal_, source.Serialize());
            message_ = "Checking the current file with the portable compiler...";
        } catch (const std::exception& error) {
            message_ = error.what();
        }
    }
    ImGui::SameLine();
    ImGui::TextDisabled("Current file only. No provider request.");
}

void ScriptAI::EditDraft(ImFont* font) {
    ImGui::TextColored(mint, "Edit proposed code");
    ImGui::TextDisabled("The draft stays local until you choose Refine draft. Apply to editor updates the source.");
    if (ImGui::Button("Keep changes")) {
        try {
            proposal_->Revise(*edit_);
            edit_.reset();
            message_ = "Draft updated locally.";
            return;
        } catch (const std::exception& error) {
            message_ = error.what();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel edit")) {
        edit_.reset();
        message_.clear();
        return;
    }
    if (!message_.empty()) ImGui::TextWrapped("%s", message_.c_str());
    ImGui::PushFont(font, 16);
    ImGui::InputTextMultiline("##draft", &*edit_, {-1, -1}, ImGuiInputTextFlags_AllowTabInput);
    ImGui::PopFont();
}

void ScriptAI::Starters() {
    ImGui::BeginChild("##ideas", {-1, 0}, ImGuiChildFlags_Borders);
    if (job_.valid()) {
        ImGui::TextColored(mint, "%s", action_ == Action::Generate ? "Preparing a draft" : "Connecting");
        ImGui::ProgressBar(-static_cast<float>(ImGui::GetTime()), {-1, 4}, "");
    } else if (scope_ == EditScope::Insert) {
        ImGui::TextColored(mint, "Start a Challenge");
        ImGui::TextDisabled("Pick an example to fill the request. Edit it before sending.");
        ImGui::Spacing();
        const bool empty = request_.empty();
        ImGui::BeginDisabled(!empty);
        if (ImGui::Button("Timed event", {140, 30})) request_ = "Write a Challenge script named FirstEvent that waits five seconds, then ends.";
        ImGui::SameLine();
        if (ImGui::Button("Camera move", {140, 30})) request_ = "Write a short camera move that focuses on this target for three seconds. Target ";
        ImGui::SameLine();
        if (ImGui::Button("Area trigger", {140, 30})) request_ = "Create a script that waits for the player's creature to approach this position. Position ";
        if (empty && !request_.empty()) focusPrompt_ = true;
        ImGui::EndDisabled();
        ImGui::Spacing();
        ImGui::TextWrapped("To attach a location, first set a pin on the map with Shift + click. Then choose Add pin to request here.");
    } else {
        ImGui::TextColored(mint, "Review changes side by side");
        ImGui::TextWrapped("Describe the change. The proposed code will appear beside the source you chose to share.");
    }
    ImGui::EndChild();
}

void ScriptAI::Review(ImFont* font) {
    const auto column = [font](const char* title, PreviewText& cache, std::string_view text, float width) {
        ImGui::BeginChild(title, {width, 0}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
        ImGui::TextColored(mint, "%s", title);
        ImGui::PushFont(font, 16);
        cache.Draw(text);
        ImGui::PopFont();
        ImGui::EndChild();
    };
    if (!proposal_->Shared().empty()) {
        column("Original", original_, proposal_->Shared(), (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f);
        ImGui::SameLine();
    }
    column("Proposed code", draft_, proposal_->Preview(), -1);
}

bool ScriptAI::Dialog(SDL_Window* window, Document& source, std::size_t cursor, Span selection, ImFont* font, std::string_view pin) {
    try {
        Poll();
    } catch (const std::exception& error) {
        message_ = error.what();
    }
    const auto display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowSizeConstraints({695, 475}, display);
    ImGui::SetNextWindowSize({std::min(930.f, display.x - 40), std::min(680.f, display.y - 35)}, ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("AI assistant")) return false;
    bool changed = false;
    try {
        if (Body(window, source, cursor, selection, font, pin) && proposal_) {
            at_ = proposal_->Begin();
            proposal_->Apply(source);
            changed = true;
            scope_ = EditScope::Insert;
            request_.clear();
            proposal_.reset();
            message_.clear();
            ImGui::CloseCurrentPopup();
        }
    } catch (const std::exception& error) {
        message_ = error.what();
    }
    ImGui::EndPopup();
    return changed;
}
}  // namespace studio::land
