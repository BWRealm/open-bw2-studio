#pragma once

#include "challenge/Assistant.h"
#include "challenge/Proposal.h"

#include <array>
#include <atomic>
#include <functional>
#include <future>
#include <optional>
#include <utility>

#include <imgui.h>
#include <SDL3/SDL.h>

namespace studio::land {
struct AssistantClient {
    std::filesystem::path (*find)(challenge::Provider) = challenge::FindAssistant;
    std::function<challenge::AssistantResult(const challenge::AssistantRequest&, const std::atomic_bool&)> run = challenge::RunAssistant;
};

class ScriptAI {
public:
    explicit ScriptAI(AssistantClient client) : client_(std::move(client)) {}
    ~ScriptAI() { cancel_ = true; }
    bool Active() const { return job_.valid() || picker_.valid() || check_.valid(); }
    bool Dialog(SDL_Window* window, challenge::Document& source, std::size_t cursor, challenge::Span selection, ImFont* font, std::string_view pin);
    std::size_t Location() const { return at_; }

private:
    AssistantClient client_;
    challenge::Provider provider_{};
    challenge::AssistantAction action_{};
    challenge::EditScope scope_{};
    std::atomic_bool cancel_{};
    std::future<challenge::AssistantResult> job_;
    std::future<std::string> picker_;
    std::optional<challenge::Proposal> proposal_;
    std::future<std::vector<challenge::CompileError>> check_;
    std::optional<std::string> edit_;
    struct ConnectionState {
        std::filesystem::path binary;
        bool discovered{}, verified{};
    };
    std::array<ConnectionState, 2> sessions_{};
    ConnectionState& Current() { return sessions_.at(static_cast<std::size_t>(provider_)); }
    std::string request_, message_;
    std::size_t at_{};
    void Pick(challenge::Provider provider);
    void Start(challenge::AssistantAction action, std::string prompt = {});
    void Poll();
    void Receive(const challenge::AssistantResult& result);
    void Connection(SDL_Window* window);
    void SignIn();
    bool ReviewActions(bool preview);
    void Review(ImFont* font);
    void Starters();
    bool focusPrompt_{};
    struct PreviewText {
        challenge::Document doc;
        float width{};
        void Draw(std::string_view code);
    };
    PreviewText original_, draft_;
    void DraftControls(const challenge::Document& source);
    void EditDraft(ImFont* font);
    void Send(const challenge::Document& source, std::size_t cursor, challenge::Span selection, std::string_view pin);
    bool Prompt(const challenge::Document& source, challenge::Span selection, std::string_view pin);
    bool Previewing() const { return proposal_ && !proposal_->Preview().empty(); }
    void Scope(const challenge::Document& source, challenge::Span selection);
    void Generate(const challenge::Document& source, std::size_t cursor, challenge::Span selection);
    bool Body(SDL_Window* window, challenge::Document& source, std::size_t cursor, challenge::Span selection, ImFont* font, std::string_view pin);
};
}  // namespace studio::land
