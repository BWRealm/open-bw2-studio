#include "Source.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace source_editor {
namespace {
char Lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

std::string Lowercase(std::string_view input) {
    std::string out(input);
    std::transform(out.begin(), out.end(), out.begin(), Lower);
    return out;
}

bool Digit(char c) { return c >= '0' && c <= '9'; }
bool Letter(char c) {
    return (Lower(c) >= 'a' && Lower(c) <= 'z') || c == '_' || static_cast<unsigned char>(c) >= 128;
}

std::string_view Word(std::string_view& text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    std::size_t n = 0;
    while (n < text.size() && (Letter(text[n]) || Digit(text[n]))) ++n;
    const auto result = text.substr(0, n);
    text.remove_prefix(n);
    return result;
}

bool IsKeyword(std::string_view word) {
    constexpr std::string_view words[]{"begin", "script", "start", "end", "if", "else", "elsif", "then", "while", "until",
                                       "wait", "seconds", "define", "run", "set", "to", "return", "and", "or", "not", "true", "false"};
    return std::find(std::begin(words), std::end(words), word) != std::end(words);
}
}  // namespace

std::size_t LineIndex::RowAt(std::size_t offset) const {
    const auto it = std::upper_bound(rows.begin(), rows.end(), offset);
    return it == rows.begin() ? 0 : static_cast<std::size_t>(it - rows.begin() - 1);
}

LineIndex Index(std::string_view text) {
    LineIndex idx;
    for (std::size_t start = 0;;) {
        const auto stop = text.find('\n', start);
        auto line = text.substr(start, stop - start);
        if (Lowercase(Word(line)) == "begin" && Lowercase(Word(line)) == "script") {
            auto name = Word(line);
            if (!name.empty()) idx.outline.push_back({std::string(name), idx.rows.size()});
        }
        idx.rows.push_back(start);
        if (stop == std::string_view::npos) break;
        start = stop + 1;
    }
    return idx;
}

std::vector<Token> Colorize(std::string_view line) {
    std::vector<Token> out;
    for (std::size_t i = 0; i < line.size();) {
        const auto first = i;
        const auto c = line[i++];
        if (c == '/' && i < line.size() && line[i] == '/') {
            out.push_back({Kind::Comment, first, line.size()});
            break;
        }
        if (c == '"') {
            while (i < line.size()) {
                if (line[i] == '\\' && i + 1 < line.size()) i += 2;
                else if (line[i++] == '"') break;
            }
            out.push_back({Kind::String, first, i});
        } else if (Digit(c)) {
            while (i < line.size() && (Digit(line[i]) || line[i] == '.')) ++i;
            out.push_back({Kind::Number, first, i});
        } else if (Letter(c)) {
            while (i < line.size() && (Letter(line[i]) || Digit(line[i]))) ++i;
            if (IsKeyword(Lowercase(line.substr(first, i - first)))) out.push_back({Kind::Keyword, first, i});
        }
    }
    return out;
}

std::vector<std::size_t> Find(std::string_view source, std::string_view query) {
    std::vector<std::size_t> results;
    if (query.empty()) return results;
    const auto folded = Lowercase(source);
    const auto term = Lowercase(query);
    for (auto i = folded.find(term); i != std::string::npos; i = folded.find(term, i + term.size()))
        results.push_back(i);
    return results;
}

std::string Position(Point point) {
    std::string result = "[";
    for (float n : point) {
        if (!std::isfinite(n)) return {};
        std::ostringstream number;
        number.imbue(std::locale::classic());
        number << std::fixed << std::setprecision(4) << n;
        auto text = number.str();
        while (text.back() == '0') text.pop_back();
        if (text.back() == '.') text.pop_back();
        if (result.size() > 1) result += ", ";
        result += text == "-0" ? "0" : text;
    }
    return result + "]";
}

Operation EditRequest::Apply(std::string_view text) {
    const int size = static_cast<int>(text.size());
    pending = false;
    Operation op{std::clamp(std::min(cursor, anchor), 0, size), std::clamp(std::max(cursor, anchor), 0, size), {}};
    op.replace.swap(insert);
    return op;
}

bool SelfTest() {
    const Buffer example;
    auto summary = Index(example.text);
    return summary.outline.size() == 1 && summary.outline[0].label == "FirstLight" && !example.Dirty() &&
           Find(example.text, "sCRiPt").size() == 2 && Position({2, 0, -1.5f}) == "[2, 0, -1.5]";
}
}  // namespace source_editor
