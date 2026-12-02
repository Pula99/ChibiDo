#include "storage.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string_view>

namespace chibido {

namespace {

// Hardening limits for untrusted state.json content
constexpr size_t kMaxJsonDepth = 32;
constexpr size_t kMaxTasks = 5000;
constexpr size_t kMaxTitleChars = 240;

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(needed, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(needed, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

void AppendJsonEscaped(std::string& out, const std::string& s) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
}

class JsonScanner {
public:
    explicit JsonScanner(std::string_view src) : s_(src) {}

    void SkipWs() {
        while (pos_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[pos_]))) {
            ++pos_;
        }
    }

    bool Consume(char c) {
        SkipWs();
        if (pos_ < s_.size() && s_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    char Peek() {
        SkipWs();
        return pos_ < s_.size() ? s_[pos_] : '\0';
    }

    static bool ParseHex4(std::string_view hex, unsigned int& code) {
        if (hex.size() != 4) return false;
        code = 0;
        for (char h : hex) {
            code <<= 4;
            if (h >= '0' && h <= '9') code |= static_cast<unsigned int>(h - '0');
            else if (h >= 'a' && h <= 'f') code |= static_cast<unsigned int>(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') code |= static_cast<unsigned int>(h - 'A' + 10);
            else return false;
        }
        return true;
    }

    bool ParseString(std::string& out) {
        SkipWs();
        if (pos_ >= s_.size() || s_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < s_.size()) {
            char c = s_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= s_.size()) return false;
                char esc = s_[pos_++];
                switch (esc) {
                    case '"':  out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/'); break;
                    case 'b':  out.push_back('\b'); break;
                    case 'f':  out.push_back('\f'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > s_.size()) return false;
                        unsigned int code = 0;
                        if (!ParseHex4(s_.substr(pos_, 4), code)) return false;
                        pos_ += 4;
                        if (code >= 0xD800 && code <= 0xDBFF) {
                            // High surrogate: combine with a following low-surrogate escape
                            unsigned int lo = 0;
                            if (pos_ + 6 <= s_.size() && s_[pos_] == '\\' && s_[pos_ + 1] == 'u' &&
                                ParseHex4(s_.substr(pos_ + 2, 4), lo) && lo >= 0xDC00 && lo <= 0xDFFF) {
                                pos_ += 6;
                                code = 0x10000 + ((code - 0xD800) << 10) + (lo - 0xDC00);
                            } else {
                                code = 0xFFFD;
                            }
                        } else if (code >= 0xDC00 && code <= 0xDFFF) {
                            code = 0xFFFD; // unpaired low surrogate
                        }
                        if (code < 0x20) {
                            // Drop embedded NUL / control characters
                        } else if (code < 0x80) {
                            out.push_back(static_cast<char>(code));
                        } else if (code < 0x800) {
                            out.push_back(static_cast<char>(0xC0 | (code >> 6)));
                            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                        } else if (code < 0x10000) {
                            out.push_back(static_cast<char>(0xE0 | (code >> 12)));
                            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                        } else {
                            out.push_back(static_cast<char>(0xF0 | (code >> 18)));
                            out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
                            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                        }
                        break;
                    }
                    default:
                        out.push_back(esc);
                        break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool ParseInt64(int64_t& val) {
        SkipWs();
        if (pos_ >= s_.size()) return false;
        size_t start = pos_;
        if (s_[pos_] == '-') ++pos_;
        bool digits = false;
        while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) {
            digits = true;
            ++pos_;
        }
        if (!digits) return false;
        std::string num(s_.substr(start, pos_ - start));
        val = std::strtoll(num.c_str(), nullptr, 10);
        return true;
    }

    bool ParseBool(bool& val) {
        SkipWs();
        if (s_.substr(pos_, 4) == "true") {
            pos_ += 4;
            val = true;
            return true;
        }
        if (s_.substr(pos_, 5) == "false") {
            pos_ += 5;
            val = false;
            return true;
        }
        return false;
    }

    bool SkipValue(size_t depth = 0) {
        if (depth > kMaxJsonDepth) return false; // prevent stack exhaustion on deeply nested input
        char c = Peek();
        if (c == '"') {
            std::string dummy;
            return ParseString(dummy);
        }
        if (c == '{') {
            Consume('{');
            if (Consume('}')) return true;
            while (true) {
                std::string k;
                if (!ParseString(k) || !Consume(':') || !SkipValue(depth + 1)) return false;
                if (Consume('}')) return true;
                if (!Consume(',')) return false;
            }
        }
        if (c == '[') {
            Consume('[');
            if (Consume(']')) return true;
            while (true) {
                if (!SkipValue(depth + 1)) return false;
                if (Consume(']')) return true;
                if (!Consume(',')) return false;
            }
        }
        if (c == 't' || c == 'f') {
            bool b = false;
            return ParseBool(b);
        }
        if (s_.substr(pos_, 4) == "null") {
            pos_ += 4;
            return true;
        }
        int64_t n = 0;
        return ParseInt64(n);
    }

private:
    std::string_view s_;
    size_t pos_ = 0;
};

struct AvatarJsonEntry {
    AvatarKind kind;
    const char* name;
};

constexpr AvatarJsonEntry kAvatarJsonMap[] = {
    { AvatarKind::Samurai,  "samurai" },
    { AvatarKind::Cat,      "cat" },
    { AvatarKind::Dog,      "dog" },
    { AvatarKind::Rabbit,   "rabbit" },
    { AvatarKind::BlackCat, "black_cat" },
};

const char* AvatarToJsonName(AvatarKind kind) {
    for (const auto& e : kAvatarJsonMap) {
        if (e.kind == kind) return e.name;
    }
    return "samurai";
}

AvatarKind AvatarFromJsonName(const std::string& name) {
    for (const auto& e : kAvatarJsonMap) {
        if (name == e.name) return e.kind;
    }
    return AvatarKind::Samurai;
}

AppState CreateDefaultState() {
    AppState st;
    st.tasks = {
        { 1, L"Finish daily focus quest", false, Priority::High },
        { 2, L"Practice 10 min deep work", false, Priority::Normal },
        { 3, L"Slice through inbox clutter", false, Priority::Normal },
        { 4, L"Drink green tea", true, Priority::Normal }
    };
    st.nextId = 5;
    return st;
}

bool ParseStateJson(const std::string& raw, AppState& out) {
    JsonScanner sc(raw);
    if (!sc.Consume('{')) return false;
    if (sc.Consume('}')) return true;

    while (true) {
        std::string key;
        if (!sc.ParseString(key) || !sc.Consume(':')) return false;

        if (key == "windowX") {
            int64_t v = -1;
            if (!sc.ParseInt64(v)) return false;
            out.windowX = static_cast<int>(std::clamp<int64_t>(v, -100000, 100000));
        } else if (key == "windowY") {
            int64_t v = -1;
            if (!sc.ParseInt64(v)) return false;
            out.windowY = static_cast<int>(std::clamp<int64_t>(v, -100000, 100000));
        } else if (key == "pinMode") {
            int64_t v = 0;
            if (!sc.ParseInt64(v)) return false;
            out.pinMode = (v == 1) ? PinMode::WorkerW : PinMode::SmartBottom;
        } else if (key == "avatar") {
            if (sc.Peek() == '"') {
                std::string av;
                if (!sc.ParseString(av)) return false;
                out.avatar = AvatarFromJsonName(av);
            } else {
                int64_t v = 0;
                if (!sc.ParseInt64(v)) return false;
                out.avatar = static_cast<AvatarKind>(std::clamp<int64_t>(v, 0, static_cast<int64_t>(kAvatarCount) - 1));
            }
        } else if (key == "startWithWindows") {
            bool b = false;
            if (!sc.ParseBool(b)) return false;
            out.startWithWindows = b;
        } else if (key == "defeatedCollapsed") {
            bool b = false;
            if (!sc.ParseBool(b)) return false;
            out.defeatedCollapsed = b;
        } else if (key == "nextId") {
            int64_t v = 1;
            if (!sc.ParseInt64(v)) return false;
            out.nextId = v > 0 ? static_cast<uint64_t>(v) : 1;
        } else if (key == "tasks") {
            if (!sc.Consume('[')) return false;
            out.tasks.clear();
            if (!sc.Consume(']')) {
                while (true) {
                    if (!sc.Consume('{')) return false;
                    TaskItem item;
                    if (!sc.Consume('}')) {
                        while (true) {
                            std::string tk;
                            if (!sc.ParseString(tk) || !sc.Consume(':')) return false;
                            if (tk == "id") {
                                int64_t v = 0;
                                if (!sc.ParseInt64(v)) return false;
                                item.id = v > 0 ? static_cast<uint64_t>(v) : 0;
                            } else if (tk == "title") {
                                std::string utf8;
                                if (!sc.ParseString(utf8)) return false;
                                item.title = Utf8ToWide(utf8);
                                if (item.title.size() > kMaxTitleChars) item.title.resize(kMaxTitleChars);
                            } else if (tk == "done") {
                                bool b = false;
                                if (!sc.ParseBool(b)) return false;
                                item.done = b;
                            } else if (tk == "priority") {
                                int64_t p = 0;
                                if (!sc.ParseInt64(p)) return false;
                                item.priority = static_cast<Priority>(std::clamp<int64_t>(p, 0, 2));
                            } else {
                                if (!sc.SkipValue()) return false;
                            }
                            if (sc.Consume('}')) break;
                            if (!sc.Consume(',')) return false;
                        }
                    }
                    if (!item.title.empty() && out.tasks.size() < kMaxTasks) {
                        out.tasks.push_back(std::move(item));
                    }
                    if (sc.Consume(']')) break;
                    if (!sc.Consume(',')) return false;
                }
            }
        } else {
            if (!sc.SkipValue()) return false;
        }

        if (sc.Consume('}')) break;
        if (!sc.Consume(',')) return false;
    }

    uint64_t maxId = 0;
    for (auto& t : out.tasks) {
        if (t.id == 0) t.id = ++maxId;
        else maxId = std::max(maxId, t.id);
    }
    if (out.nextId <= maxId) out.nextId = maxId + 1;
    if (out.nextId == 0) out.nextId = 1; // wrap-around guard
    return true;
}

} // namespace

std::wstring GetAppDataDirectory() {
    PWSTR appData = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData)) && appData) {
        dir = std::wstring(appData) + L"\\ChibiDo";
        CoTaskMemFree(appData);
    } else {
        dir = L".";
    }
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

std::wstring GetStateFilePath() {
    return GetAppDataDirectory() + L"\\state.json";
}

AppState LoadAppState() {
    std::wstring path = GetStateFilePath();
    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        // Migrate existing quests seamlessly from previous ShogunDone folder if present
        PWSTR appData = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData)) && appData) {
            std::wstring legacy = std::wstring(appData) + L"\\ShogunDone\\state.json";
            CoTaskMemFree(appData);
            if (CopyFileW(legacy.c_str(), path.c_str(), TRUE)) {
                hFile = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            }
        }
    }
    if (hFile == INVALID_HANDLE_VALUE) {
        AppState def = CreateDefaultState();
        SaveAppStateAtomic(def);
        return def;
    }

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(hFile, &size) || size.QuadPart <= 0 || size.QuadPart > 2 * 1024 * 1024) {
        CloseHandle(hFile);
        return CreateDefaultState();
    }

    std::string buf(static_cast<size_t>(size.QuadPart), '\0');
    DWORD readBytes = 0;
    BOOL ok = ReadFile(hFile, buf.data(), static_cast<DWORD>(buf.size()), &readBytes, nullptr);
    CloseHandle(hFile);

    if (!ok || readBytes == 0) {
        return CreateDefaultState();
    }
    buf.resize(readBytes);

    AppState parsed;
    if (!ParseStateJson(buf, parsed)) {
        return CreateDefaultState();
    }
    return parsed;
}

bool SaveAppStateAtomic(const AppState& state) {
    std::string json;
    json.reserve(1024 + state.tasks.size() * 64);
    json += "{\n";
    json += "  \"windowX\": " + std::to_string(state.windowX) + ",\n";
    json += "  \"windowY\": " + std::to_string(state.windowY) + ",\n";
    json += "  \"pinMode\": " + std::to_string(static_cast<int>(state.pinMode)) + ",\n";
    json += std::string("  \"avatar\": \"") + AvatarToJsonName(state.avatar) + "\",\n";
    json += "  \"startWithWindows\": " + std::string(state.startWithWindows ? "true" : "false") + ",\n";
    json += "  \"defeatedCollapsed\": " + std::string(state.defeatedCollapsed ? "true" : "false") + ",\n";
    json += "  \"nextId\": " + std::to_string(state.nextId) + ",\n";
    json += "  \"tasks\": [\n";
    for (size_t i = 0; i < state.tasks.size(); ++i) {
        const auto& t = state.tasks[i];
        json += "    { \"id\": " + std::to_string(t.id) + ", \"title\": ";
        AppendJsonEscaped(json, WideToUtf8(t.title));
        json += ", \"done\": " + std::string(t.done ? "true" : "false");
        json += ", \"priority\": " + std::to_string(static_cast<int>(t.priority)) + " }";
        if (i + 1 < state.tasks.size()) json.push_back(',');
        json.push_back('\n');
    }
    json += "  ]\n}\n";

    std::wstring dir = GetAppDataDirectory();
    std::wstring tmpPath = dir + L"\\state.tmp";
    std::wstring dstPath = dir + L"\\state.json";

    HANDLE hFile = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return false;
    }

    DWORD written = 0;
    BOOL ok = WriteFile(hFile, json.data(), static_cast<DWORD>(json.size()), &written, nullptr);
    if (ok) {
        FlushFileBuffers(hFile);
    }
    CloseHandle(hFile);

    if (!ok || written != json.size()) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }

    return MoveFileExW(tmpPath.c_str(), dstPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
}

} // namespace chibido
