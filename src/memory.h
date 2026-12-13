// memory.h - what she remembers between sessions.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "persona.h"

struct StoredTurn {
    std::string role;  // "user" | "assistant"
    std::string text;
};

class Memory {
public:
    explicit Memory(std::filesystem::path dir);

    bool load();
    void saveProfile();

    void addTurn(const std::string& role, const std::string& text);
    const std::vector<StoredTurn>& turns() const { return turns_; }

    // Recent turns, newest last, capped for the model's context window.
    std::vector<StoredTurn> recent(size_t maxTurns) const;

    // Things worth remembering, phrased so she can bring them up later.
    std::vector<std::string> facts() const { return facts_; }
    void remember(const std::string& fact);
    void forget();

    void writeDiary(const Persona& persona, int sessionTurns, const std::string& daySummary);
    std::string diaryText(size_t maxBytes = 4000) const;

    const std::filesystem::path& dir() const { return dir_; }
    int dayCount() const { return dayCount_; }

    // profile fields
    std::string companionName = "Akane";
    std::string userName = "you";
    std::string lastSeen;

private:
    void extractFact(const std::string& userText);
    std::filesystem::path dir_;
    std::vector<StoredTurn> turns_;
    std::vector<std::string> facts_;
    int dayCount_ = 1;

    static std::string today();
};
