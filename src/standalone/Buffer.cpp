#include "Source.h"

#include <chrono>
#include <fstream>
#include <system_error>

namespace source_editor {
namespace {
namespace fs = std::filesystem;
constexpr std::size_t maxBytes = 8 * 1024 * 1024;
constexpr std::string_view bom = "\xef\xbb\xbf";

// Keep the original delimiter at each line index. New lines follow the
// first delimiter in the file. No newline implies the template default.
std::string_view NextDelimiter(std::string_view& bytes, std::string_view fallback) {
    const auto start = bytes.find_first_of("\r\n");
    if (start == bytes.npos) {
        bytes = {};
        return fallback;
    }
    bytes.remove_prefix(start);
    const auto delimiter = bytes.substr(0, bytes.starts_with("\r\n") ? 2 : 1);
    bytes.remove_prefix(delimiter.size());
    return delimiter;
}

bool ValidText(std::string_view bytes) {
    std::size_t i = 0;
    while (i < bytes.size()) {
        unsigned char current = bytes[i++];
        if (!current) return false;
        if (current < 0x80) continue;
        if (current < 0xc2 || current > 0xf4) return false;
        const unsigned n = current < 0xe0 ? 1 : current < 0xf0 ? 2 : 3;
        if (bytes.size() - i < n) return false;
        const unsigned char next = bytes[i];
        if ((current == 0xe0 && next < 0xa0) || (current == 0xed && next >= 0xa0) ||
            (current == 0xf0 && next < 0x90) || (current == 0xf4 && next > 0x8f)) return false;
        for (unsigned j = 0; j < n; ++j)
            if ((bytes[i++] & 0xc0) != 0x80) return false;
    }
    return true;
}

std::string Read(const fs::path& path, std::string& bytes) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) return "Choose a regular text file.";
    std::ifstream in(path, std::ios::binary);
    if (!in) return "Could not open the file for reading.";
    char block[16384];
    while (in) {
        in.read(block, sizeof(block));
        bytes.append(block, static_cast<std::size_t>(in.gcount()));
        if (bytes.size() > maxBytes) return "Choose a text file no larger than 8 MiB.";
    }
    return in.eof() && !in.bad() ? "" : "Could not read the complete file.";
}

struct StagingArea {
    fs::path dir;
    ~StagingArea() {
        std::error_code ec;
        fs::remove(dir / "content", ec);
        fs::remove(dir, ec);
    }
};

std::string Write(const fs::path& path, std::string_view bytes, const std::string* expected, bool overwrite) {
    std::error_code ec;
    auto parent = path.parent_path();
    auto stamp = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    auto folder = parent / (".studio-save-" + stamp);
    if (!fs::create_directory(folder, ec)) return "Cannot write in this folder. Choose another destination.";
    StagingArea cleanup{folder};
    const auto staged = folder / "content";
    std::ofstream out(staged, std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.close();
    if (!out) return "Could not write a complete file. Your edits are still open.";

    auto status = fs::symlink_status(path, ec);
    if (ec && ec != std::errc::no_such_file_or_directory) return "Could not inspect the destination.";
    const bool exists = fs::exists(status);
    if (exists && !fs::is_regular_file(status)) return "Choose a regular file, not a link or folder.";
    if (expected) {
        std::string previous;
        if (!exists || !Read(path, previous).empty() || previous != *expected)
            return "File changed on disk. Save As to a separate file to preserve both versions.";
    } else if (exists && !overwrite) {
        return "A file already exists at this location.";
    }

    if (exists) {
        fs::permissions(staged, status.permissions(), ec);
        if (ec) return "Could not preserve file permissions.";
        fs::rename(staged, path, ec);
    } else {
        fs::copy_file(staged, path, fs::copy_options::none, ec);
    }
    return ec ? "Could not save this file. Check permissions or choose another name." : "";
}
}  // namespace

std::string Buffer::Open(const fs::path& path) {
    std::string raw;
    if (auto error = Read(path, raw); !error.empty()) return error;
    if (!ValidText(raw)) return "Only UTF-8 text files are supported. Binary files cannot be opened.";
    std::string decoded;
    signature_ = raw.starts_with(bom);
    for (auto i = signature_ ? bom.size() : 0; i < raw.size(); ++i) {
        if (raw[i] == '\r') {
            if (i + 1 < raw.size() && raw[i + 1] == '\n') ++i;
            decoded += '\n';
        } else decoded += raw[i];
    }
    file = path;
    bytes_ = std::move(raw);
    original_ = text = std::move(decoded);
    return {};
}

std::string Buffer::Save(const fs::path& path, bool allowOverwrite) {
    if (!ValidText(text)) return "The document contains invalid UTF-8.";
    std::string raw;
    if (signature_) raw += bom;
    std::string_view source = bytes_;
    auto probe = source;
    const auto fallback = NextDelimiter(probe, "\n");
    for (char c : text) {
        if (c == '\n') raw += NextDelimiter(source, fallback);
        else raw += c;
    }
    if (raw.size() > maxBytes) return "The text exceeds the editor limit of 8 MiB.";
    if (auto error = Write(path, raw, file == path ? &bytes_ : nullptr, allowOverwrite); !error.empty()) return error;
    bytes_ = std::move(raw);
    file = path;
    original_ = text;
    return {};
}
}  // namespace source_editor
