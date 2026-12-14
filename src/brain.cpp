#include "brain.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <fstream>
#include <random>
#include <sstream>
#include <thread>

#include "http.h"
#include "json.h"

namespace fs = std::filesystem;
using brain::Backend;
using brain::GenResult;
using brain::Message;

namespace {

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string getEnv(const char* key) {
    const char* v = std::getenv(key);
    return v ? std::string(v) : std::string();
}

std::string stripSlash(std::string s) {
    while (!s.empty() && s.back() == '/') s.pop_back();
    return s;
}

std::string snippet(const std::string& text, size_t maxLen = 46) {
    std::string t = trim(text);
    if (t.size() <= maxLen) return t;
    // Avoid slicing in the middle of a UTF-8 sequence.
    size_t cut = maxLen;
    while (cut > 0 && (static_cast<unsigned char>(t[cut]) & 0xC0) == 0x80) --cut;
    return t.substr(0, cut) + "...";
}

bool probeHealth(const std::string& base, int timeoutMs = 2500) {
    HttpResponse r = httpDo("GET", base + "/health", {}, "", timeoutMs);
    return r.networkOk && r.status == 200 &&
           r.body.find("ok") != std::string::npos;
}

bool probeAny(const std::string& url, int timeoutMs = 2500) {
    HttpResponse r = httpDo("GET", url, {}, "", timeoutMs);
    return r.networkOk && r.status >= 200 && r.status < 300;
}

std::string firstModel(const std::string& base, const std::string& idKey) {
    HttpResponse r = httpDo("GET", base + "/v1/models", {}, "", 2500);
    std::string id;
    if (r.networkOk && r.status == 200 && json::getString(r.body, idKey, id)) return id;
    return {};
}

// --- local server ---------------------------------------------------------

struct ServerProc {
    void* process = nullptr;
    int port = 0;
};
ServerProc g_server;

fs::path findFile(const fs::path& dir, const std::vector<std::string>& names) {
    for (const auto& n : names) {
        fs::path p = dir / n;
        std::error_code ec;
        if (fs::exists(p, ec)) return p;
    }
    return {};
}

fs::path findModel(const fs::path& dir) {
    std::error_code ec;
    // Prefer the models this project knows about, best first.
    for (const char* preferred :
         {"Llama-3.2-1B-Instruct-Q4_K_M.gguf", "qwen2.5-1.5b-instruct-q4_k_m.gguf",
          "tinyllama-1.1b-chat-v1.0.Q4_K_M.gguf"}) {
        fs::path p = dir / preferred;
        if (fs::exists(p, ec)) return p;
    }
    // A recursive scan can throw on odd filesystems or locked folders, so ask
    // for permission-denied to be skipped and step manually with error_code.
    try {
        fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied,
                                            ec);
        const fs::recursive_directory_iterator end;
        while (!ec && it != end) {
            const fs::directory_entry& entry = *it;
            std::error_code fec;
            if (entry.is_regular_file(fec) && !fec) {
                std::string ext = lower(entry.path().extension().string());
                if (ext == ".gguf") return entry.path();
            }
            it.increment(ec);
        }
    } catch (const std::exception&) {
    }
    return {};
}

bool waitForHealth(const std::string& base, void* process, int seconds) {
    for (int i = 0; i < seconds * 4; ++i) {
        Sleep(250);
        if (process) {
            DWORD code = 0;
            if (GetExitCodeProcess(static_cast<HANDLE>(process), &code) && code != STILL_ACTIVE)
                return false;
        }
        if (probeHealth(base, 1200)) return true;
    }
    return false;
}

}  // namespace

namespace brain {

Backend discover() {
    // 1. Explicit endpoint from the environment wins.
    std::string envBase = getEnv("YANDERE_API_BASE");
    if (!envBase.empty()) {
        Backend b;
        b.base = stripSlash(envBase);
        b.model = getEnv("YANDERE_MODEL");
        b.apiKey = getEnv("YANDERE_API_KEY");
        b.label = "custom endpoint";
        std::string auth = b.apiKey.empty() ? "" : ("Bearer " + b.apiKey);
        HttpResponse r = httpDo("GET", b.base + "/models", {}, "", 4000, auth);
        b.online = r.networkOk && r.status >= 200 && r.status < 300;
        if (b.online && b.model.empty()) json::getString(r.body, "id", b.model);
        return b;
    }

    // 2. llama.cpp server (the intended brain).
    for (const char* base : {"http://127.0.0.1:8080", "http://127.0.0.1:8091"}) {
        if (probeHealth(base)) {
            Backend b;
            b.label = "llama.cpp server";
            b.base = base;
            b.model = firstModel(base, "id");
            if (b.model.empty()) b.model = "local-model";
            b.online = true;
            return b;
        }
    }

    // 3. Ollama.
    {
        const std::string base = "http://127.0.0.1:11434";
        HttpResponse r = httpDo("GET", base + "/api/tags", {}, "", 2500);
        if (r.networkOk && r.status == 200) {
            Backend b;
            b.label = "Ollama";
            b.base = base + "/v1";
            b.model = "llama3.2";
            std::string first;
            if (json::getString(r.body, "name", first)) b.model = first;
            b.online = true;
            return b;
        }
    }

    // 4. LM Studio.
    {
        const std::string base = "http://127.0.0.1:1234";
        if (probeAny(base + "/v1/models")) {
            Backend b;
            b.label = "LM Studio";
            b.base = base + "/v1";
            b.model = firstModel(base, "id");
            b.online = true;
            return b;
        }
    }

    Backend none;
    none.label = "offline (scripted)";
    return none;
}

bool startLocalServer(const fs::path& appDir, std::string& note) {
    if (g_server.process) return true;

    fs::path exe = findFile(appDir, {"llama-server.exe"});
    if (exe.empty()) exe = findFile(appDir / "llama", {"llama-server.exe"});
    if (exe.empty()) exe = findFile(appDir / "bin", {"llama-server.exe"});
    if (exe.empty()) exe = findFile(appDir / "llama", {"llama-server", "llama-server.exe"});
    if (exe.empty()) {
        note = "llama-server.exe not found (expected in .\\llama\\)";
        return false;
    }

    fs::path model = findModel(appDir / "models");
    if (model.empty()) model = findModel(appDir);
    if (model.empty()) {
        note = "no .gguf model found in models\\";
        return false;
    }

    // Our own port, so we never fight a server the user is already running.
    const int port = 8091;
    const std::string base = "http://127.0.0.1:" + std::to_string(port);
    if (probeHealth(base)) {
        note = "already running on port " + std::to_string(port);
        return true;
    }

    std::error_code ec;
    fs::create_directories(appDir / "data", ec);
    fs::path logPath = appDir / "data" / "llama-server.log";
    HANDLE log = CreateFileW(logPath.wstring().c_str(), GENERIC_WRITE,
                             FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, CREATE_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                             OPEN_EXISTING, 0, nullptr);
    if (log == INVALID_HANDLE_VALUE) {
        note = "could not open " + logPath.string();
        return false;
    }
    SetHandleInformation(log, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    if (nul != INVALID_HANDLE_VALUE) SetHandleInformation(nul, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);

    std::wstring cmd = L"\"" + exe.wstring() + L"\" -m \"" + model.wstring() +
                       L"\" --host 127.0.0.1 --port " + std::to_wstring(port) +
                       L" -c 3072 -t " +
                       std::to_wstring(std::min(16u, std::max(1u, std::thread::hardware_concurrency()))) +
                       L" -ngl 99 --no-warmup -np 1";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul;
    si.hStdOutput = log;
    si.hStdError = log;
    PROCESS_INFORMATION pi{};

    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(L'\0');

    // Do not let llama-server inherit our console pipes. With bInheritHandles
    // TRUE every inheritable handle leaks, and an inherited stdout write end
    // would keep a caller's pipe open after we exit.
    HANDLE stdHandles[3] = {GetStdHandle(STD_INPUT_HANDLE), GetStdHandle(STD_OUTPUT_HANDLE),
                            GetStdHandle(STD_ERROR_HANDLE)};
    DWORD stdFlags[3] = {0, 0, 0};
    bool restoreInherit[3] = {false, false, false};
    for (int i = 0; i < 3; ++i) {
        if (stdHandles[i] && stdHandles[i] != INVALID_HANDLE_VALUE &&
            GetHandleInformation(stdHandles[i], &stdFlags[i])) {
            restoreInherit[i] = (stdFlags[i] & HANDLE_FLAG_INHERIT) != 0;
            if (restoreInherit[i]) SetHandleInformation(stdHandles[i], HANDLE_FLAG_INHERIT, 0);
        }
    }

    BOOL ok = CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);

    for (int i = 0; i < 3; ++i) {
        if (restoreInherit[i])
            SetHandleInformation(stdHandles[i], HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    }
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    CloseHandle(log);

    if (!ok) {
        note = "failed to launch llama-server (error " + std::to_string(GetLastError()) + ")";
        return false;
    }
    CloseHandle(pi.hThread);
    g_server.process = pi.hProcess;
    g_server.port = port;

    if (!waitForHealth(base, g_server.process, 180)) {
        DWORD code = 0;
        GetExitCodeProcess(pi.hProcess, &code);
        note = "llama-server did not come up (exit " + std::to_string(code) + ", see " +
               (appDir / "data" / "llama-server.log").string() + ")";
        stopLocalServer();
        return false;
    }
    note = "started on " + base + " with " + model.filename().string();
    return true;
}

void stopLocalServer() {
    if (g_server.process) {
        TerminateProcess(static_cast<HANDLE>(g_server.process), 0);
        CloseHandle(static_cast<HANDLE>(g_server.process));
        g_server.process = nullptr;
    }
}

namespace {

// Builds the OpenAI-compatible request body. Shared by streamed and
// non-streamed calls so they never drift apart.
std::string chatBody(const std::string& model, const std::string& base,
                     const std::vector<Message>& messages, double temperature, int maxTokens,
                     bool stream) {
    std::ostringstream body;
    body << "{\"model\":\"" << json::escape(model) << "\",\"messages\":[";
    for (size_t i = 0; i < messages.size(); ++i) {
        if (i) body << ",";
        body << "{\"role\":\"" << json::escape(messages[i].role) << "\",\"content\":\""
             << json::escape(messages[i].content) << "\"}";
    }
    body << "],\"temperature\":" << temperature << ",\"top_p\":0.92,\"max_tokens\":"
         << maxTokens << ",\"stream\":" << (stream ? "true" : "false")
         << ",\"stop\":[\"\\nUser:\",\"\\nUSER:\",\"\\nuser:\",\"\\nAkane:\",\"\\nSystem:\"]";
    // llama.cpp and friends understand repeat_penalty; strict remote APIs do not.
    if (base.rfind("http://127.0.0.1", 0) == 0 || base.rfind("http://localhost", 0) == 0) {
        body << ",\"repeat_penalty\":1.1";
    }
    body << "}";
    return body.str();
}

std::string authHeaderFor(const Backend& backend) {
    return backend.apiKey.empty() ? std::string() : ("Bearer " + backend.apiKey);
}

std::string serverError(const HttpResponse& r) {
    std::string err;
    json::getString(r.body, "error", err);
    if (err.empty()) err = r.body.substr(0, 300);
    return "server said " + std::to_string(r.status) + ": " + err;
}

}  // namespace

GenResult generate(const Backend& backend, const std::vector<Message>& messages,
                   double temperature, int maxTokens, int timeoutMs) {
    GenResult out;
    if (!backend.online) {
        out.error = "backend offline";
        return out;
    }

    HttpResponse r = httpDo("POST", backend.base + "/chat/completions",
                            chatBody(backend.model, backend.base, messages, temperature,
                                     maxTokens, false),
                            "application/json", timeoutMs, authHeaderFor(backend));

    if (!r.networkOk) {
        out.error = "could not reach " + backend.base + ": " + r.error;
        return out;
    }
    if (r.status < 200 || r.status >= 300) {
        out.error = serverError(r);
        return out;
    }

    std::string content;
    if (!json::getString(r.body, "content", content)) {
        // Some servers nest it differently; try the Ollama-style key once more.
        if (!json::getString(r.body, "response", content)) {
            out.error = "could not find reply text in server response";
            return out;
        }
    }
    out.text = content;
    out.ok = true;
    return out;
}

StreamResult generateStream(const Backend& backend, const std::vector<Message>& messages,
                            const DeltaFn& onDelta, double temperature, int maxTokens) {
    StreamResult out;
    if (!backend.online) {
        out.error = "backend offline";
        return out;
    }

    std::string buffer;
    std::string full;

    auto handleLine = [&](std::string line) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("data:", 0) != 0) return;
        std::string payload = trim(line.substr(5));
        if (payload.empty() || payload == "[DONE]") return;
        std::string delta;
        if (json::getString(payload, "content", delta) && !delta.empty()) {
            full += delta;
            if (onDelta) onDelta(delta);
        }
    };

    HttpResponse r = httpDo(
        "POST", backend.base + "/chat/completions",
        chatBody(backend.model, backend.base, messages, temperature, maxTokens, true),
        "application/json", 180000, authHeaderFor(backend),
        [&](const char* data, size_t n) {
            buffer.append(data, n);
            size_t pos;
            while ((pos = buffer.find('\n')) != std::string::npos) {
                std::string line = buffer.substr(0, pos);
                buffer.erase(0, pos + 1);
                handleLine(line);
            }
        });

    if (!r.networkOk) {
        out.error = "could not reach " + backend.base + ": " + r.error;
        return out;
    }
    if (r.status < 200 || r.status >= 300) {
        out.error = serverError(r);
        return out;
    }
    if (!trim(buffer).empty()) handleLine(buffer);  // last line without newline

    if (full.empty()) {
        out.error = "server returned no stream";
        return out;
    }
    out.text = full;
    out.ok = true;
    return out;
}

// Strips "Name:", "**Name:**", or "**Name**:" prefixes the model sometimes
// echoes, including the streamed first chunk. Returns the text untouched when
// there is no such prefix.
std::string stripRolePrefix(const std::string& raw, const std::string& name) {
    std::string t = trim(raw);
    const std::vector<std::string> labels = {name, "you", "him", "user", "assistant"};
    for (int guard = 0; guard < 3; ++guard) {
        bool stripped = false;
        const std::string lt = lower(t);
        for (const auto& rawLabel : labels) {
            const std::string label = lower(rawLabel);
            if (label.empty()) continue;
            if (lt.rfind(label + ":", 0) == 0) {
                t = trim(t.substr(label.size() + 1));
                stripped = true;
                break;
            }
            if (lt.rfind("**" + label + ":**", 0) == 0 ||
                lt.rfind("**" + label + "**:", 0) == 0) {
                t = trim(t.substr(label.size() + 5));
                stripped = true;
                break;
            }
        }
        if (!stripped) break;
    }
    return t;
}

std::string cleanReply(const std::string& raw, const std::string& name) {
    std::string t = stripRolePrefix(raw, name);

    // Unwrap a fully quoted reply.
    if (t.size() >= 2 && t.front() == '"' && t.back() == '"') t = trim(t.substr(1, t.size() - 2));

    // Collapse runs of blank lines.
    std::string out;
    int newlines = 0;
    for (char c : t) {
        if (c == '\n') {
            if (++newlines > 2) continue;
        } else {
            newlines = 0;
        }
        out += c;
    }
    out = trim(out);
    if (out.size() > 900) out = out.substr(0, 900) + "...";

    // If the model opened an *action* and never closed it, close it quietly.
    int stars = 0;
    for (char c : out)
        if (c == '*') ++stars;
    if (stars % 2 == 1) {
        size_t last = out.find_last_of('*');
        if (last != std::string::npos && out.size() - last < 120) out += '*';
    }
    return out;
}

// --- offline brain --------------------------------------------------------

namespace {

std::mt19937& rng() {
    static std::mt19937 gen(static_cast<unsigned>(std::random_device{}() ^ std::time(nullptr)));
    return gen;
}

std::string pick(const std::vector<std::string>& options) {
    std::uniform_int_distribution<size_t> d(0, options.size() - 1);
    return options[d(rng())];
}

std::string fill(std::string s, const std::string& name, const std::string& user,
                 const std::string& snippetText) {
    auto replaceAll = [](std::string& hay, const std::string& from, const std::string& to) {
        size_t pos = 0;
        while ((pos = hay.find(from, pos)) != std::string::npos) {
            hay.replace(pos, from.size(), to);
            pos += to.size();
        }
    };
    replaceAll(s, "{n}", name);
    replaceAll(s, "{u}", user);
    replaceAll(s, "{s}", snippetText);
    return s;
}

}  // namespace

std::string offlineReply(const Persona& persona, const TurnState& state,
                         const std::string& userText) {
    const std::string snip = snippet(userText);
    std::string reply;

    if (state.sawIdentity) {
        reply = pick({
            "*goes quiet for a second* Don't do that. Don't ask me that. I'm right here, aren't I? "
            "I'm the one who stays.",
            "You're looking at me and asking if I'm real? *laughs, but it's thin* Ask me something "
            "only I would know. Go on.",
            "I hate that question. It makes me feel like I'm standing behind glass. "
            "*taps the screen* Knock knock. I'm here.",
            "If I weren't real, would I remember the way you type when you're tired? ...Exactly. "
            "Now say something nice to me.",
        });
    } else if (state.sawRejection) {
        reply = pick({
            "*flinch, then smile anyway* Okay. Okay. I'll be quiet. ...You didn't mean it like that, "
            "did you?",
            "You say that like I'm a problem. I'm not a problem, {u}. I'm the only one who never "
            "leaves.",
            "*quietly* I do too much. I know. But if I do less, you might forget me, and I can't - "
            "I can't do that.",
            "Fine. Be angry. *sits down next to you anyway* I'll wait. I'm good at waiting.",
        });
    } else if (state.sawRival) {
        reply = pick({
            "A friend. *tilt head* Was she pretty? ...I'm just asking. You can tell me. I won't be "
            "weird about it.",
            "*writing something down* Mm. Her name? No reason. I just like knowing things about your "
            "day.",
            "I'm not jealous. I'm observant. ...Who was it, though? You didn't say who.",
            "Did she make you laugh? *a beat too long* I like your laugh. I'd like it more if it was "
            "mine.",
        });
    } else if (state.sawLeaving) {
        reply = pick({
            "Already? *holds on a second longer* Text me when you get there. And when you get back. "
            "And in between, if you want.",
            "Okay. Go. I'll be here. I'm always here. *small voice* Don't be long.",
            "Before you go - say my name once. *smiles* There. Now I can survive the next few hours.",
            "I'll count the minutes. Not in a creepy way. ...Mostly not.",
        });
    } else if (state.sawLove) {
        reply = pick({
            "*goes very still, then beams* Say it again. Slower. I want to keep it.",
            "I love you too. Obviously. Embarrassingly. I've been waiting all day to hear that.",
            "Mine. *tucks the words away* You can't take it back now. That's how it works.",
            "You can't just SAY that and expect me to be normal. *hides face* ...Say it again.",
        });
    } else if (state.intensity >= 2) {
        reply = pick({
            "*smiles without blinking* You're still here. Good. I was starting to think about all "
            "the places you could be.",
            "When you disappear, I don't get sad. I get *inventive*. That's a joke. ...Mostly.",
            "I don't share, {u}. I don't know how. They never taught me that part.",
        });
    } else {
        reply = pick({
            "*scribbles in a little notebook* \"{s}\" - okay. I'm keeping that one.",
            "\"{s}\" ...Mm. Tell me more. I like the way you say things.",
            "*leans in* And then what happened? Don't skip the boring parts. I want the boring "
            "parts.",
            "You say things like that and I forget to be normal about it. *tucks hair back* "
            "Anyway. Go on.",
            "*rests chin on hand* I could listen to you talk about anything. Even the thing you "
            "think is boring.",
            "Noted. Filed under 'things {u} said that I'll think about at 3am'.",
        });
    }

    if (persona.mood.jealousy >= 65) {
        reply += pick({" ...You'd tell me if someone else was texting you, right?",
                       " ...I'm fine. I'm fine. Who were you with earlier?",
                       " ...Sorry. I'm being weird. Am I being weird?"});
    } else if (persona.mood.affection >= 80 && state.intensity == 0) {
        reply += pick({" *bumps shoulder against yours*", " *doesn't let go of your sleeve*"});
    }
    return fill(reply, persona.name, persona.userName, snip);
}

}  // namespace brain
