// brain.h - where the llama lives.
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "persona.h"

namespace brain {

struct Message {
    std::string role;  // "system" | "user" | "assistant"
    std::string content;
};

struct Backend {
    std::string label;   // shown to the user
    std::string base;    // e.g. http://127.0.0.1:8080
    std::string model;   // model id passed through to the server
    std::string apiKey;  // optional, for remote OpenAI-compatible endpoints
    bool online = false;
};

struct GenResult {
    bool ok = false;
    std::string text;
    std::string error;
};

// Looks for llama.cpp server, Ollama, LM Studio and any custom endpoint from
// the environment. Returns the first one that answers.
Backend discover();

// Tries to launch a bundled/copied llama-server.exe with the first .gguf it can
// find next to the app. Returns true if it came up.
bool startLocalServer(const std::filesystem::path& appDir, std::string& note);
void stopLocalServer();

GenResult generate(const Backend& backend, const std::vector<Message>& messages,
                   double temperature = 0.75, int maxTokens = 60, int timeoutMs = 180000);

// Same request, but with stream:true. onDelta fires for every token as it
// arrives, so the UI can print while she is still thinking. Falls back to
// nothing: the caller decides whether to retry non-streamed.
using DeltaFn = std::function<void(const std::string&)>;
struct StreamResult {
    bool ok = false;
    std::string text;
    std::string error;
};
StreamResult generateStream(const Backend& backend, const std::vector<Message>& messages,
                           const DeltaFn& onDelta, double temperature = 0.75,
                           int maxTokens = 60);

// No model installed, or the server died: still say something in character.
std::string offlineReply(const Persona& persona, const TurnState& state,
                         const std::string& userText);

// Strips role prefixes, stray quotes and runaway output from a model reply.
std::string cleanReply(const std::string& raw, const std::string& name);

// Removes an echoed "Name:" / "**Name:**" prefix without other cleanup.
std::string stripRolePrefix(const std::string& raw, const std::string& name);

}  // namespace brain
