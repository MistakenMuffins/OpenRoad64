#include "json.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <format>

namespace {

constexpr int MAX_DEPTH = 64;  // each level uses stack, so a file can't go as deep as it likes

class Parser {
public:
    explicit Parser(std::string_view text) : m_text(text) {}

    std::optional<Json> parse(std::string& error) {
        if (m_text.starts_with("\xEF\xBB\xBF")) {
            m_at = 3;  // a mark that some editors put at the start of UTF-8 files
        }
        Json json;
        if (readValue(json, 0)) {
            skipSpace();
            if (m_at == m_text.size()) {
                return json;
            }
            fail("text after the end");
        }
        const auto line = 1 + std::count(m_text.begin(), m_text.begin() + static_cast<std::ptrdiff_t>(std::min(m_at, m_text.size())), '\n');
        error = "line " + std::to_string(line) + ": " + m_error;
        return std::nullopt;
    }

private:
    bool fail(const char* what) {
        if (m_error.empty()) {
            m_error = what;
        }
        return false;
    }

    void skipSpace() {
        while (m_at < m_text.size() && std::string_view(" \t\r\n").find(m_text[m_at]) != std::string_view::npos) {
            m_at++;
        }
    }

    bool take(char wanted) {
        skipSpace();
        if (m_at < m_text.size() && m_text[m_at] == wanted) {
            m_at++;
            return true;
        }
        return false;
    }

    bool takeWord(std::string_view word) {
        if (!m_text.substr(m_at).starts_with(word)) {
            return false;
        }
        m_at += word.size();
        return true;
    }

    bool readValue(Json& json, int depth) {
        skipSpace();
        if (m_at == m_text.size()) {
            return fail("ends too early");
        }
        if (depth == MAX_DEPTH) {
            return fail("too many levels");
        }
        switch (m_text[m_at]) {
        case '{': return readObject(json, depth);
        case '[': return readList(json, depth);
        case '"': return readString(json.value.emplace<std::string>());
        default: break;
        }
        if (takeWord("true")) {
            json.value = true;
        } else if (takeWord("false")) {
            json.value = false;
        } else if (takeWord("null")) {
            json.value = nullptr;
        } else {
            return readNumber(json);
        }
        return true;
    }

    bool readObject(Json& json, int depth) {
        m_at++;
        auto& object = json.value.emplace<Json::Object>();
        std::vector<std::string_view> names;
        if (take('}')) {
            return true;
        }
        do {
            skipSpace();
            std::string name;
            if (m_at == m_text.size() || m_text[m_at] != '"') {
                return fail("expected a name in quotes");
            }
            if (!readString(name)) {
                return false;
            }
            if (!take(':')) {
                return fail("expected ':' after the name");
            }
            object.emplace_back(std::move(name), Json());
            if (!readValue(object.back().second, depth + 1)) {
                return false;
            }
        } while (take(','));
        for (const auto& member : object) {
            names.push_back(member.first);
        }
        std::sort(names.begin(), names.end());
        const auto twice = std::adjacent_find(names.begin(), names.end());
        if (twice != names.end()) {
            return fail(("'" + std::string(*twice) + "' is there twice").c_str());
        }
        return take('}') || fail("expected ',' or '}'");
    }

    bool readList(Json& json, int depth) {
        m_at++;
        auto& list = json.value.emplace<Json::List>();
        if (take(']')) {
            return true;
        }
        do {
            if (!readValue(list.emplace_back(), depth + 1)) {
                return false;
            }
        } while (take(','));
        return take(']') || fail("expected ',' or ']'");
    }

    bool readNumber(Json& json) {
        const char* const first = m_text.data() + m_at;
        const char* const last = m_text.data() + m_text.size();
        // from_chars also reads "inf" and "nan", which JSON doesn't have.
        const char start = *first == '-' && first + 1 != last ? first[1] : *first;
        double number = 0;
        const auto [end, problem] = std::from_chars(first, last, number);
        if (start < '0' || start > '9' || problem != std::errc()) {
            return fail("expected a value");
        }
        m_at += static_cast<std::size_t>(end - first);
        json.value = number;
        return true;
    }

    bool readHex(std::uint32_t& code) {
        const std::string_view digits = m_text.substr(m_at, 4);
        const auto [end, problem] = std::from_chars(digits.data(), digits.data() + digits.size(), code, 16);
        if (digits.size() != 4 || problem != std::errc() || end != digits.data() + 4) {
            return fail("expected four hex digits after \\u");
        }
        m_at += 4;
        return true;
    }

    bool readEscapedCode(std::string& out) {
        std::uint32_t code = 0;
        if (!readHex(code)) {
            return false;
        }
        if (code >= 0xD800 && code < 0xDC00) {  // the first half of a rarer character
            std::uint32_t second = 0;
            if (!takeWord("\\u") || !readHex(second) || second < 0xDC00 || second > 0xDFFF) {
                return fail("half a character after \\u");
            }
            code = 0x10000 + ((code - 0xD800) << 10) + (second - 0xDC00);
        } else if (code >= 0xDC00 && code <= 0xDFFF) {
            return fail("half a character after \\u");
        }
        if (code < 0x80) {
            out += static_cast<char>(code);
        } else if (code < 0x800) {
            out += static_cast<char>(0xC0 | (code >> 6));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else if (code < 0x10000) {
            out += static_cast<char>(0xE0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (code >> 18));
            out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }
        return true;
    }

    bool readString(std::string& out) {
        m_at++;
        while (m_at < m_text.size()) {
            const char c = m_text[m_at++];
            if (c == '"') {
                return true;
            }
            if (static_cast<unsigned char>(c) < 0x20) {
                m_at--;
                return fail("a line ends inside quotes");
            }
            if (c != '\\') {
                out += c;
                continue;
            }
            if (m_at == m_text.size()) {
                break;
            }
            switch (m_text[m_at++]) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u':
                if (!readEscapedCode(out)) {
                    return false;
                }
                break;
            default: return fail("unknown character after \\");
            }
        }
        return fail("quotes that don't end");
    }

    std::string_view m_text;
    std::size_t m_at = 0;
    std::string m_error;
};

}  // namespace

const Json* Json::find(std::string_view name) const {
    if (const Object* object = as<Object>()) {
        for (const auto& member : *object) {
            if (member.first == name) {
                return &member.second;
            }
        }
    }
    return nullptr;
}

std::optional<Json> parseJson(std::string_view text, std::string& error) {
    return Parser(text).parse(error);
}

namespace {

void writeText(std::string& out, const std::string& text) {
    out += '"';
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            out += std::format("\\u{:04x}", static_cast<unsigned>(c));
        } else {
            out += c;
        }
    }
    out += '"';
}

void writeValue(std::string& out, const Json& json, int depth) {
    constexpr const char* INDENT = "    ";
    const auto newLine = [&out](int indents) {
        out += '\n';
        for (int i = 0; i < indents; i++) {
            out += INDENT;
        }
    };
    if (const bool* const is_true = json.as<bool>()) {
        out += *is_true ? "true" : "false";
    } else if (const double* const number = json.as<double>()) {
        out += std::isfinite(*number) ? std::format("{}", *number) : "null";  // JSON has no other numbers
    } else if (const std::string* const text = json.as<std::string>()) {
        writeText(out, *text);
    } else if (const Json::List* const list = json.as<Json::List>()) {
        out += '[';
        for (std::size_t i = 0; i < list->size(); i++) {
            out += i > 0 ? "," : "";
            newLine(depth + 1);
            writeValue(out, (*list)[i], depth + 1);
        }
        if (!list->empty()) {
            newLine(depth);
        }
        out += ']';
    } else if (const Json::Object* const object = json.as<Json::Object>()) {
        out += '{';
        for (std::size_t i = 0; i < object->size(); i++) {
            out += i > 0 ? "," : "";
            newLine(depth + 1);
            writeText(out, (*object)[i].first);
            out += ": ";
            writeValue(out, (*object)[i].second, depth + 1);
        }
        if (!object->empty()) {
            newLine(depth);
        }
        out += '}';
    } else {
        out += "null";
    }
}

}  // namespace

std::string writeJson(const Json& json) {
    std::string out;
    writeValue(out, json, 0);
    out += '\n';
    return out;
}
