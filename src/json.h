// json.h - just enough JSON for talking to llama.cpp / Ollama / LM Studio.
//
// We never build a document tree: we escape strings on the way out and scan
// for a single key on the way back in. That keeps the app dependency-free.
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>

namespace json {

inline std::string escape(const std::string& in) {
    std::string out;
    out.reserve(in.size() + 16);
    for (unsigned char c : in) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);  // UTF-8 passes through
                }
        }
    }
    return out;
}

inline void appendUtf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out += static_cast<char>(cp);
    } else if (cp <= 0x7FF) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp <= 0xFFFF) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

// i must point at the opening quote. Advances i past the closing quote.
inline bool parseString(const std::string& s, size_t& i, std::string& out) {
    if (i >= s.size() || s[i] != '"') return false;
    ++i;
    out.clear();
    while (i < s.size()) {
        char c = s[i++];
        if (c == '"') return true;
        if (c != '\\') {
            out += c;
            continue;
        }
        if (i >= s.size()) return false;
        char e = s[i++];
        switch (e) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                if (i + 4 > s.size()) return false;
                uint32_t cp = 0;
                for (int k = 0; k < 4; ++k) {
                    char h = s[i++];
                    cp <<= 4;
                    if (h >= '0' && h <= '9') cp |= static_cast<uint32_t>(h - '0');
                    else if (h >= 'a' && h <= 'f') cp |= static_cast<uint32_t>(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') cp |= static_cast<uint32_t>(h - 'A' + 10);
                    else return false;
                }
                // Surrogate pair -> single code point.
                if (cp >= 0xD800 && cp <= 0xDBFF && i + 6 <= s.size() &&
                    s[i] == '\\' && s[i + 1] == 'u') {
                    uint32_t lo = 0;
                    size_t j = i + 2;
                    bool ok = true;
                    for (int k = 0; k < 4; ++k) {
                        char h = s[j++];
                        lo <<= 4;
                        if (h >= '0' && h <= '9') lo |= static_cast<uint32_t>(h - '0');
                        else if (h >= 'a' && h <= 'f') lo |= static_cast<uint32_t>(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') lo |= static_cast<uint32_t>(h - 'A' + 10);
                        else { ok = false; break; }
                    }
                    if (ok && lo >= 0xDC00 && lo <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        i = j;
                    }
                }
                appendUtf8(out, cp);
                break;
            }
            default: out += e; break;
        }
    }
    return false;
}

// Finds "key": "value" and returns the value. `from` lets callers resume.
inline bool getString(const std::string& doc, const std::string& key,
                      std::string& out, size_t from = 0) {
    const std::string needle = "\"" + key + "\"";
    size_t pos = doc.find(needle, from);
    while (pos != std::string::npos) {
        size_t i = pos + needle.size();
        while (i < doc.size() && isspace(static_cast<unsigned char>(doc[i]))) ++i;
        if (i < doc.size() && doc[i] == ':') {
            ++i;
            while (i < doc.size() && isspace(static_cast<unsigned char>(doc[i]))) ++i;
            if (i < doc.size() && doc[i] == '"') {
                size_t start = i;
                std::string value;
                if (parseString(doc, i, value)) {
                    out = value;
                    return true;
                }
                (void)start;
            }
        }
        pos = doc.find(needle, pos + 1);
    }
    return false;
}

}  // namespace json
