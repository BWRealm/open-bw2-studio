#include "Source.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
using namespace source_editor;

namespace {
void Check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void TestSource() {
    EditRequest edit;
    edit.cursor = 1;
    edit.Select(5, 8);
    Check(edit.Apply("abc").start == 3 && !edit.pending, "deferred jump clamps when source changes");
    edit.Select(1, 2);
    edit.insert = "letter";
    auto op = edit.Apply("abc");
    Check(op.start == 1 && op.end == 2 && op.replace == "letter" && edit.insert.empty(), "insertion replaces selected text once");
    Check(SelfTest(), "packaged self-test");
    auto lines = Index("begin script Sunrise\n  start\n// begin script Fake\nend script Sunrise\n");
    Check(lines.rows.size() == 5 && lines.rows.back() == 69, "line index includes blank last line");
    Check(lines.outline.size() == 1 && lines.outline.front().label == "Sunrise", "outline ignores comments and endings");
    Check(lines.RowAt(20) == 0 && lines.RowAt(21) == 1, "choose correct line at newline");
    Check(Index("").rows.size() == 1 && Index("BEGIN SCRIPT First(A)").outline.at(0).label == "First", "empty and uppercase source");
    auto matches = Find("A cat Cat cat", "CAT");
    Check(matches.size() == 3 && matches.front() == 2 && matches.back() == 10, "case folded search");
    Check(Find("script", "").empty() && Find("abc", "abcd").empty(), "empty query and end boundary");
    Check(Find("船 \xc3\xa7", "\xc3\xa7").at(0) == 4, "UTF-8 search uses byte offsets");
    auto parts = Colorize("wait 2.5 seconds \"//ok\" // note");
    Check(parts.size() == 5 && parts[0].kind == Kind::Keyword && parts[1].kind == Kind::Number &&
          parts[3].kind == Kind::String && parts[4].kind == Kind::Comment, "strings and comments have independent bounds");
    Check(Position({123.5f, 22.0f, -0.75f}) == "[123.5, 22, -0.75]", "coordinates use decimal points");
    Check(Position({0.0f, 0.0f, 0.0f}) == "[0, 0, 0]", "origin");
}

void Write(const fs::path& file, const std::string& bytes) {
    std::ofstream stream(file, std::ios::binary);
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    Check(stream.good(), "temporary test write");
}

void TestFiles(const fs::path& dir) {
    const fs::path file = dir / fs::path(u8"First 雪.txt");
    const std::string signature = "\xef\xbb\xbf";
    Write(file, signature + "start\r\nHello\r\n");
    Buffer b;
    Check(!b.Dirty() && b.file.empty(), "template starts clean");
    Check(b.Open(file).empty() && b.text == "start\nHello\n" && !b.Dirty(), "open UTF-8 BOM and CRLF");
    b.text += "end\n";
    Check(b.Dirty(), "editing marks the document dirty");
    Check(b.Save(file).empty() && !b.Dirty(), "overwrite known version");
    std::ifstream in(file, std::ios::binary);
    Check(std::string(std::istreambuf_iterator<char>(in), {}) == signature + "start\r\nHello\r\nend\r\n", "preserve encoding");
    in.close();
    b.text = "ours";
    Write(file, "theirs");
    Check(!b.Save(file).empty() && b.text == "ours" && b.Dirty(), "external changes block a save");
    const auto other = dir / "other.txt";
    Write(other, "occupied");
    Check(!b.Save(other).empty() && b.file == file && b.Dirty(), "new target cannot be overwritten silently");
    Check(b.Save(other, true).empty() && b.file == other && !b.Dirty(), "confirmed overwrite");
    b.text += " more";
    const auto copy = dir / "copy.txt";
    Check(b.Save(copy).empty() && !b.Dirty(), "new file");
    Buffer reopened;
    Check(reopened.Open(copy).empty() && reopened.text == "ours more", "saved copy opens");
    Write(file, "first\r\nsecond\nthird\r\n");
    Check(reopened.Open(file).empty(), "mixed line endings");
    reopened.text += "more\n";
    Check(reopened.Save(file).empty(), "save mixed text");
    std::ifstream mixed(file, std::ios::binary);
    Check(std::string(std::istreambuf_iterator<char>(mixed), {}) == "first\r\nsecond\nthird\r\nmore\r\n", "preserve each original newline");
    mixed.close();
    Write(file, std::string("N\0UL", 4));
    Check(!b.Open(file).empty() && b.file == copy && b.text == "ours more", "binary input leaves state intact");
    Write(file, "\xf0\x9f");
    Check(!b.Open(file).empty(), "partial UTF-8 sequence");
    Write(file, "\xc0\x80");
    Check(!b.Open(file).empty(), "overlong UTF-8 sequence");
    Write(file, "\xed\xa0\x80");
    Check(!b.Open(file).empty(), "UTF-16 surrogate rejected");
    Check(!b.Open(dir).empty() && !b.Save(dir, true).empty(), "directories rejected");
    b.text = "unsaved";
    Check(!b.Save(dir / "missing" / "a.txt").empty() && b.file == copy && b.Dirty(), "save failure leaves buffer dirty");
    fs::remove(copy);
    Check(!b.Save(copy).empty(), "external deletion is an edit");
}
}  // namespace

int main() {
    auto dir = fs::temp_directory_path() / ("studio-text-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    try {
        TestSource();
        Check(fs::create_directory(dir), "isolated test directory");
        try {
            TestFiles(dir);
        } catch (...) {
            fs::remove_all(dir);
            throw;
        }
        fs::remove_all(dir);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
