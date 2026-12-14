// persona.h - the yandere. Mood meters, trigger analysis, prompt crafting.
#pragma once

#include <string>
#include <vector>

struct Mood {
    int affection = 34;   // how much she loves you
    int trust = 28;       // how safe she feels
    int jealousy = 8;     // spikes when rivals appear
    int obsession = 52;   // baseline: she is already a little too much
    int patience = 62;    // how long before she snaps

    void clamp();
};

struct TurnState {
    std::string label;      // "sweet", "jealous", "unhinged", ...
    std::string directive;  // instruction injected into the system prompt
    int intensity = 0;      // 0 calm .. 3 about to lose it
    bool sawRival = false;
    bool sawLeaving = false;
    bool sawLove = false;
    bool sawRejection = false;
    bool sawIdentity = false;
    bool sawLoyalty = false;
    std::string trigger;    // first notable word, for UI flavour
};

class Persona {
public:
    std::string name = "Akane";
    std::string userName = "you";
    // From config.txt: what language she answers in, and how long she talks.
    std::string language = "English";
    std::string brevity = "1-2 sentences, max 25 words";
    // Optional: contents of persona.txt, so the user can rewrite her sheet.
    std::string customSheet;
    // Her most recent diary entry, included so she remembers the last visit.
    std::string diaryExcerpt;
    Mood mood;

    // Updates the meters from what the user just said, then derives the
    // label/directive used for this turn.
    TurnState react(const std::string& userInput);

    // Stable part of the prompt (persona, examples, remembered facts). Kept
    // byte-identical between turns so llama-server can reuse its prompt cache.
    std::string systemPrompt(const std::vector<std::string>& memories) const;

    // Volatile part for this turn (mood, meters, directive, brevity reminder).
    // Sent as the last system message, right before the user's line.
    std::string turnInstruction(const TurnState& state) const;

    // Template used the first time we write persona.txt.
    static std::string defaultTemplate();

    // Short human summary, e.g. "jealous, trying to smile".
    std::string statusLine() const;

    // Human-readable mood, e.g. "jealous, trying to smile".
    std::string moodFlavor() const;

    void soften();  // called after a warm exchange / on reset
};

std::string lowerAscii(std::string s);
