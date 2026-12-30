#pragma once

#include <array>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace source_editor {
struct Symbol {
    std::string label;
    std::size_t row;
};

struct LineIndex {
    std::vector<std::size_t> rows;
    std::vector<Symbol> outline;
    std::size_t RowAt(std::size_t offset) const;
};

enum class Kind { Keyword, Number, String, Comment };
struct Token {
    Kind kind;
    std::size_t begin, end;
};

using Point = std::array<float, 3>;
LineIndex Index(std::string_view text);
std::vector<Token> Colorize(std::string_view line);
std::vector<std::size_t> Find(std::string_view source, std::string_view query);
std::string Position(Point point);
bool SelfTest();

struct Operation {
    int start{}, end{};
    std::string replace;
};

struct EditRequest {
    int cursor{}, anchor{};
    bool pending{};
    std::string insert;

    void Select(int begin, int end) {
        pending = true;
        cursor = end;
        anchor = begin;
    }
    Operation Apply(std::string_view text);
};

struct Buffer {
    std::string text = "begin script FirstLight\nstart\n    wait 1 seconds\nend script FirstLight\n";
    std::filesystem::path file;
    std::string Open(const std::filesystem::path& path);
    std::string Save(const std::filesystem::path& path, bool allowOverwrite = false);
    bool Dirty() const { return text != original_; }
private:
    std::string original_ = text;
    std::string bytes_;
    bool signature_{};
};
}  // namespace source_editor
