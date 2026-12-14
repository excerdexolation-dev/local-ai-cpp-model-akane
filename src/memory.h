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

    // Older user turns that share words with `query`, best match first.
    // `skipRecent` leaves the most recent messages alone (they are already
    // being sent verbatim), so this only surfaces things from earlier.
    std::vector<StoredTurn> relevant(const std::string& query, size_t maxTurns,
                                     size_t skipRecent = 0) const;

    // Her most recent diary entry, trimmed for the prompt.
    std::string lastDiaryEntry(size_t maxBytes = 420) const;

    size_t turnCount() const { return turns_.size(); }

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
