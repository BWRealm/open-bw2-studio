#include "Editor.h"

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <utility>

namespace source_editor {
namespace fs = std::filesystem;
namespace {
std::string Utf8(const fs::path& file) {
    const auto bytes = file.u8string();
    return {bytes.begin(), bytes.end()};
}
fs::path FromUtf8(std::string_view text) {
    return fs::path(std::u8string(text.begin(), text.end()));
}
}  // namespace

Editor::Editor(SDL_Window* window, const char* path) : window_(window) {
    Reindex();
    Notice("Open a UTF-8 source file or edit the template.");
    if (path) Request(Command::Open, FromUtf8(path));
}

void Editor::Notice(std::string message, bool error) {
    error_ = error;
    status_ = std::move(message);
}

void Editor::Choose(bool save) {
    if (dialog_) return;
    dialog_ = std::make_shared<Dialog>();
    dialog_->saving = save;
    if (save) dialog_->suggestion = doc_.file.empty() ? "FirstLight.txt" : Utf8(doc_.file);
    // A native dialog can complete on a system thread after the frame has ended.
    using Shared = std::shared_ptr<Dialog>;
    auto* owned = new Shared(dialog_);
    static constexpr SDL_DialogFileFilter filters[] = {{"Text source", "txt"}, {"All files", "*"}};
    const SDL_DialogFileCallback callback = [](void* data, const char* const* files, int) {
        std::unique_ptr<Shared> holder(static_cast<Shared*>(data));
        auto& result = **holder;
        std::scoped_lock lock(result.lock);
        if (!files) result.error = SDL_GetError();
        else if (*files) result.path = *files;
        result.ready = true;
    };
    if (save) SDL_ShowSaveFileDialog(callback, owned, window_, filters, 2, dialog_->suggestion.c_str());
    else SDL_ShowOpenFileDialog(callback, owned, window_, filters, 2, nullptr, false);
}

void Editor::ReceiveDialog() {
    auto answer = dialog_;
    if (!answer) return;
    std::scoped_lock lock(answer->lock);
    if (!answer->ready) return;
    dialog_.reset();
    if (answer->path.empty()) {
        pending_ = Command::None;
        if (!answer->error.empty()) Notice(answer->error, true);
        return;
    }
    auto file = FromUtf8(answer->path);
    if (answer->saving) SaveAs(file);
    else Request(Command::Open, file);
}

void Editor::Request(Command command, fs::path path) {
    if (pending_ != Command::None || !overwrite_.empty() || dialog_) return;
    nextFile_ = std::move(path);
    pending_ = command;
    if (doc_.Dirty()) waiting_ = true;
    else Continue();
}

void Editor::Continue() {
    const auto command = std::exchange(pending_, Command::None);
    if (command == Command::None) return;
    if (command == Command::Quit) {
        quitting_ = true;
        return;
    }
    if (command == Command::Open) {
        if (auto error = doc_.Open(nextFile_); !error.empty()) {
            Notice(error, true);
            return;
        }
        Notice("Source opened.");
    } else {
        doc_ = Buffer{};
        Notice("Template loaded. Save As to choose a project folder.");
    }
    edit_ = {};
    query_.clear();
    focusEditor_ = true;
    ++revision_;
    Reindex();
}

void Editor::SaveAs(const fs::path& path, bool replace) {
    std::error_code ec;
    if (!replace && path != doc_.file && fs::exists(path, ec)) {
        overwrite_ = path;
        return;
    }
    if (auto error = doc_.Save(path, replace); !error.empty()) {
        pending_ = Command::None;
        Notice(error, true);
        return;
    }
    Notice("Saved " + Utf8(path.filename()));
    Continue();
}

void Editor::Save() {
    if (doc_.file.empty()) Choose(true);
    else SaveAs(doc_.file);
}

void Editor::Confirm() {
    constexpr auto flags = ImGuiWindowFlags_AlwaysAutoResize;
    if (waiting_) {
        waiting_ = false;
        ImGui::OpenPopup("Unsaved changes");
    }
    if (ImGui::BeginPopupModal("Unsaved changes", nullptr, flags)) {
        ImGui::TextUnformatted("Save changes before continuing?");
        if (ImGui::Button("Save")) {
            ImGui::CloseCurrentPopup();
            Save();
        }
        ImGui::SameLine();
        if (ImGui::Button("Discard")) {
            ImGui::CloseCurrentPopup();
            Continue();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            pending_ = Command::None;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (!overwrite_.empty() && !ImGui::IsPopupOpen("Replace existing file?"))
        ImGui::OpenPopup("Replace existing file?");
    if (ImGui::BeginPopupModal("Replace existing file?", nullptr, flags)) {
        ImGui::TextUnformatted("Saving here replaces this file on disk.");
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 30 * ImGui::GetFontSize());
        ImGui::TextUnformatted(Utf8(overwrite_).c_str());
        ImGui::PopTextWrapPos();
        if (ImGui::Button("Replace")) {
            const auto path = std::exchange(overwrite_, {});
            ImGui::CloseCurrentPopup();
            SaveAs(path, true);
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            overwrite_.clear();
            pending_ = Command::None;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void Editor::Handle(const SDL_Event& event) {
    if (dialog_ || pending_ != Command::None || !overwrite_.empty()) return;
    if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) Request(Command::Quit);
    if (event.type == SDL_EVENT_DROP_FILE && event.drop.data) Request(Command::Open, FromUtf8(event.drop.data));
    if (event.type != SDL_EVENT_KEY_DOWN || event.key.repeat) return;
#ifdef __APPLE__
    constexpr auto shortcut = SDL_KMOD_GUI;
#else
    constexpr auto shortcut = SDL_KMOD_CTRL;
#endif
    if (event.key.key == SDLK_F3) Search((event.key.mod & SDL_KMOD_SHIFT) != 0);
    if (!(event.key.mod & shortcut)) return;
    switch (event.key.key) {
    case SDLK_N: Request(Command::New); break;
    case SDLK_O: Choose(false); break;
    case SDLK_S:
        if (event.key.mod & SDL_KMOD_SHIFT) Choose(true);
        else Save();
        break;
    case SDLK_F: focusFind_ = true; break;
    default: break;
    }
}

void Editor::Reindex() {
    lines_ = Index(doc_.text);
    found_ = Find(doc_.text, query_);
    match_ = 0;
}

void Editor::Search(bool reverse) {
    if (found_.empty()) return;
    if (edit_.cursor == static_cast<int>(found_[match_] + query_.size()) && edit_.anchor == static_cast<int>(found_[match_])) {
        const auto step = reverse ? found_.size() - 1 : 1;
        match_ = (match_ + step) % found_.size();
    }
    const int start = static_cast<int>(found_[match_]);
    edit_.Select(start, start + static_cast<int>(query_.size()));
}

void Editor::Coordinates() {
    ImGui::SeparatorText("Coordinates");
    ImGui::TextDisabled("X          Y          Z");
    ImGui::SetNextItemWidth(-1);
    ImGui::InputFloat3("##xyz", coordinates_.data(), "%.3f");
    const auto formatted = Position(coordinates_);
    ImGui::BeginDisabled(formatted.empty());
    if (ImGui::Button("Insert")) edit_.insert = formatted;
    ImGui::SameLine();
    if (ImGui::Button("Copy")) ImGui::SetClipboardText(formatted.c_str());
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##name", "Bookmark name", &label_);
    if (ImGui::Button("Add bookmark", {-1, 0})) {
        bookmarks_.push_back({label_.empty() ? formatted : label_, coordinates_});
        label_.clear();
    }
    ImGui::EndDisabled();
    ImGui::TextDisabled("Available until you close Studio");
    for (std::size_t i = 0; i < bookmarks_.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        bool remove = ImGui::SmallButton("x");
        ImGui::SameLine();
        if (ImGui::Selectable(bookmarks_[i].name.c_str())) coordinates_ = bookmarks_[i].value;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Position(bookmarks_[i].value).c_str());
        ImGui::PopID();
        if (remove) {
            bookmarks_.erase(bookmarks_.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    }
}

void Editor::Sidebar() {
    ImGui::SeparatorText("Find");
    ImGui::SetNextItemWidth(-1);
    if (std::exchange(focusFind_, false)) ImGui::SetKeyboardFocusHere();
    const bool enter = ImGui::InputTextWithHint("##find", "Search source", &query_, ImGuiInputTextFlags_EnterReturnsTrue);
    if (ImGui::IsItemEdited()) {
        found_ = Find(doc_.text, query_);
        match_ = 0;
    }
    ImGui::BeginDisabled(found_.empty());
    if (ImGui::Button("Prev")) Search(true);
    ImGui::SameLine();
    if (ImGui::Button("Next") || enter) Search(false);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("%zu found", found_.size());

    ImGui::SeparatorText("Scripts");
    if (lines_.outline.empty()) ImGui::TextDisabled("No scripts found.");
    else {
        const int count = static_cast<int>(lines_.outline.size());
        ImGui::BeginChild("Outline", {0, std::min(count, 6) * ImGui::GetTextLineHeightWithSpacing()});
        ImGuiListClipper clip;
        clip.Begin(count);
        while (clip.Step()) {
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                const auto& item = lines_.outline[i];
                ImGui::PushID(i);
                const auto title = std::to_string(item.row + 1) + "  " + item.label;
                if (ImGui::Selectable(title.c_str())) {
                    const int start = static_cast<int>(lines_.rows[item.row]);
                    edit_.Select(start, start);
                }
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
    }
    Coordinates();
}

void Editor::StatusBar() {
    const auto row = lines_.RowAt(edit_.cursor);
    const auto caret = std::min(static_cast<std::size_t>(edit_.cursor), doc_.text.size());
    const auto width = std::count_if(doc_.text.begin() + lines_.rows[row], doc_.text.begin() + caret,
                                     [](unsigned char c) { return (c & 0xc0) != 0x80; });
    ImGui::TextDisabled("Ln %zu   Col %zu   UTF-8", row + 1, static_cast<std::size_t>(width) + 1);
    ImGui::SameLine();
    ImGui::TextColored(error_ ? ImVec4(1, 0.61f, 0.50f, 1) : ImVec4(0.42f, 0.82f, 0.76f, 1), "%s", status_.c_str());
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", status_.c_str());
}

bool Editor::Draw() {
    ReceiveDialog();
    auto* screen = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(screen->WorkPos);
    ImGui::SetNextWindowSize(screen->WorkSize);
    ImGui::Begin("Studio", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::BeginDisabled(dialog_ || pending_ != Command::None || !overwrite_.empty());
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored({0.39f, 0.90f, 0.78f, 1}, "CHALLENGE");
    ImGui::SameLine();
    if (ImGui::Button("New")) Request(Command::New);
    ImGui::SameLine();
    if (ImGui::Button("Open")) Choose(false);
    ImGui::SameLine();
    if (ImGui::Button("Save")) Save();
    ImGui::SameLine();
    if (ImGui::Button("Save As")) Choose(true);
    ImGui::SameLine();
    ImGui::Text("%s%s", doc_.Dirty() ? "* " : "", doc_.file.empty() ? "Untitled.txt" : Utf8(doc_.file.filename()).c_str());
    if (!doc_.file.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Utf8(doc_.file).c_str());
    ImGui::Separator();
    const float height = std::max(5 * ImGui::GetFontSize(), ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing());
    const float width = std::min(17 * ImGui::GetFontSize(), ImGui::GetContentRegionAvail().x * 0.42f);
    ImGui::BeginChild("Tools", {width, height}, ImGuiChildFlags_Borders);
    Sidebar();
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("Source", {0, height});
    TextArea();
    ImGui::EndChild();
    StatusBar();
    ImGui::EndDisabled();
    Confirm();
    ImGui::End();
    return !quitting_;
}
}  // namespace source_editor
