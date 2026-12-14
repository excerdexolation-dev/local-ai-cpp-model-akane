// settings.h - the user-facing config.txt. Header-only so the build stays simple.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace settings {

namespace fs = std::filesystem;

inline std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

inline std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

struct Settings {
    std::string companionName;  // empty = keep the saved name / default
    std::string userName;       // empty = ask/learn it in chat
    std::string language = "English";
    std::string replyLength = "normal";  // short | normal | long
    std::string theme = "rose";          // rose | violet | mint | mono
    std::string model;                   // optional .gguf filename from models/
    std::string backend;                 // optional http://host:port
    int typingMs = -1;                   // -1 = not set
    double temperature = -1.0;           // -1 = not set
};

inline std::string defaultFile() {
    return
        "# Akane - settings\n"
        "# Every line is optional. Delete the # in front of a line to use it.\n"
        "# Changes apply on the next launch, or type /reload in chat.\n"
        "\n"
        "# Her name, and yours. (In chat you can also use /name and /me.)\n"
        "# companion_name=Akane\n"
        "# user_name=\n"
        "\n"
        "# What language she speaks. Any language name works.\n"
        "# language=English\n"
        "\n"
        "# How much she says: short, normal, or long.\n"
        "# reply_length=normal\n"
        "\n"
        "# Terminal colours: rose, violet, mint, ocean, mono.\n"
        "# theme=rose\n"
        "\n"
        "# Typewriter speed in milliseconds (0 = instant, default 9).\n"
        "# typing_ms=9\n"
        "\n"
        "# Creativity: 0.5 calm and safe, 1.1 wild. Default 0.75.\n"
        "# temperature=0.75\n"
        "\n"
        "# Optional: force a model file in models\\ and/or an endpoint URL.\n"
        "# model=Llama-3.2-1B-Instruct-Q4_K_M.gguf\n"
        "# backend=http://127.0.0.1:8091\n";
}

inline Settings load(const fs::path& path) {
    Settings s;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#' || t[0] == ';') continue;
        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string key = lower(trim(t.substr(0, eq)));
        std::string val = trim(t.substr(eq + 1));
        if (val.size() >= 2 && val.front() == '"' && val.back() == '"')
            val = val.substr(1, val.size() - 2);

        if (key == "companion_name" || key == "her_name" || key == "name")
            s.companionName = val;
        else if (key == "user_name" || key == "your_name" || key == "me")
            s.userName = val;
        else if (key == "language" || key == "lang")
            s.language = val.empty() ? "English" : val;
        else if (key == "reply_length" || key == "length") {
            std::string v = lower(val);
            if (v == "short" || v == "normal" || v == "long") s.replyLength = v;
        } else if (key == "theme" || key == "colors") {
            std::string v = lower(val);
            if (v == "rose" || v == "violet" || v == "mint" || v == "mono" ||
                v == "grey" || v == "gray" || v == "ocean")
                s.theme = v;
        } else if (key == "model" || key == "gguf")
            s.model = val;
        else if (key == "backend" || key == "api_base")
            s.backend = val;
        else if (key == "typing_ms" || key == "speed")
            s.typingMs = std::max(0, std::atoi(val.c_str()));
        else if (key == "temperature" || key == "temp") {
            double d = std::atof(val.c_str());
            if (d >= 0.1 && d <= 1.5) s.temperature = d;
        }
    }
    return s;
}

// True if key exists as an uncommented line in the file.
inline bool hasActive(const fs::path& path, const std::string& key) {
    std::ifstream in(path);
    std::string line;
    const std::string want = lower(key);
    while (std::getline(in, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#' || t[0] == ';') continue;
        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        if (lower(trim(t.substr(0, eq))) == want) return true;
    }
    return false;
}

// Rewrites key=value in place and keeps the rest of the file (comments, order).
// Appends the key if it is not present as an active line.
inline void setInFile(const fs::path& path, const std::string& key, const std::string& value) {
    std::ifstream in(path);
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line)) lines.push_back(line);
    in.close();

    const std::string want = lower(key);
    bool found = false;
    for (auto& l : lines) {
        std::string t = trim(l);
        if (t.empty() || t[0] == '#' || t[0] == ';') continue;
        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        if (lower(trim(t.substr(0, eq))) == want) {
            l = key + "=" + value;
            found = true;
            break;
        }
    }
    if (!found) lines.push_back(key + "=" + value);

    std::ofstream out(path, std::ios::trunc);
    for (const auto& l : lines) out << l << "\n";
}

}  // namespace settings
