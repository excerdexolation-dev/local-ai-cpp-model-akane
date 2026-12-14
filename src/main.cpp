// yandere-llama - a llama-brained yandere girlfriend for your terminal.
//
// Run it, install a model with setup-llama.ps1 (or point it at Ollama / LM
// Studio), and talk. She remembers.

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "brain.h"
#include "console.h"
#include "memory.h"
#include "persona.h"
#include "settings.h"

namespace fs = std::filesystem;

namespace {

struct Options {
    bool offline = false;
    bool noType = false;
    bool noStream = false;
    int typeDelay = 9;
    bool typeDelaySet = false;
    std::string name;
    std::string userName;
    std::string backend;
    std::string model;
    std::string configPath;
};

void printHelp() {
    term::grey();
    term::write(
        "\nusage: yandere.exe [options]\n\n"
        "  --offline        skip the model, use her scripted fallback brain\n"
        "  --backend URL    use a specific OpenAI-compatible endpoint\n"
        "  --model NAME     model id to send to that endpoint\n"
        "  --name NAME      rename her (default: Akane)\n"
        "  --me NAME        tell her your name\n"
        "  --config FILE    use a different settings file (default: config.txt)\n"
        "  --no-type        print replies instantly\n"
        "  --no-stream      wait for the full reply instead of streaming tokens\n"
        "  --speed MS       typewriter delay per character (default 9)\n"
        "  --help           this text\n\n"
        "env: YANDERE_API_BASE, YANDERE_MODEL, YANDERE_API_KEY\n"
        "     YANDERE_DATA (where memories live), YANDERE_NO_TYPE=1\n\n");
    term::reset();
}

Options parseArgs(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&](std::string& dst) {
            if (i + 1 < argc) dst = argv[++i];
        };
        if (a == "--offline") o.offline = true;
        else if (a == "--no-type") o.noType = true;
        else if (a == "--no-stream") o.noStream = true;
        else if (a == "--help" || a == "-h") { printHelp(); std::exit(0); }
        else if (a == "--name") next(o.name);
        else if (a == "--me") next(o.userName);
        else if (a == "--backend") next(o.backend);
        else if (a == "--model") next(o.model);
        else if (a == "--config") next(o.configPath);
        else if (a == "--speed") {
            std::string v;
            next(v);
            if (!v.empty()) {
                o.typeDelay = std::max(0, std::atoi(v.c_str()));
                o.typeDelaySet = true;
            }
        }
    }
    return o;
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string replaceAll(std::string s, const std::string& from, const std::string& to) {
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

fs::path executableDir() {
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(sizeof(buf) / sizeof(buf[0])));
    if (n == 0) return fs::current_path();
    return fs::path(std::wstring(buf, n)).parent_path();
}

// The exe normally lives in build\; the llama runtime and models live in the
// project root. Look at the exe, its parent, then the working directory.
fs::path appRoot(const fs::path& exeDir) {
    std::error_code ec;
    const std::vector<fs::path> candidates = {exeDir, exeDir.parent_path(), fs::current_path()};
    for (const auto& c : candidates) {
        if (fs::exists(c / "llama", ec) || fs::exists(c / "models", ec)) return c;
    }
    return exeDir;
}

std::string readTextFile(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::string s((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return s;
}

void writeTextFile(const fs::path& p, const std::string& s) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << s;
}

// Maps config.txt reply_length to a line the model understands.
std::string brevityFor(const std::string& length) {
    std::string v = length;
    for (char& c : v) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (v == "short") return "1 short sentence, max 12 words";
    if (v == "long") return "2-3 sentences, max 45 words";
    return "1-2 sentences, max 25 words";
}

// persona.txt is canon. Re-read it on start and on /reload so edits apply
// without a rebuild. Supports {name}, {user}, {user_pos}, {user_name}.
void loadSheet(const fs::path& root, Persona& persona) {
    fs::path sheetPath = root / "persona.txt";
    if (!fs::exists(sheetPath)) writeTextFile(sheetPath, Persona::defaultTemplate());

    const bool unnamed = persona.userName.empty() || persona.userName == "you";
    const std::string subject = unnamed ? "you" : persona.userName;
    const std::string possessive = unnamed ? "your" : persona.userName + "'s";

    std::string sheet = readTextFile(sheetPath);
    sheet = replaceAll(sheet, "{name}", persona.name);
    sheet = replaceAll(sheet, "{user_pos}", possessive);
    sheet = replaceAll(sheet, "{user_name}", subject);
    sheet = replaceAll(sheet, "{user}", subject);
    // Old templates wrote "{user}'s"; make the unnamed case grammatical too.
    sheet = replaceAll(sheet, "you's", "your");

    std::string cleanSheet;
    std::istringstream ss(sheet);
    std::string line;
    while (std::getline(ss, line)) {
        if (!trim(line).empty() && line[0] != '#') cleanSheet += line + "\n";
    }
    persona.customSheet = cleanSheet;
}

void banner(const std::string& name) {
    term::pink();
    term::bold();
    term::write("\n        .        .        .\n");
    term::write("     .  \\      |      /  .\n");
    term::write("        \\     |     /\n");
    term::write("   .  ---  " + name + "  ---  .\n");
    term::write("        /     |     \\\n");
    term::write("     .  /      |      \\  .\n");
    term::write("        '        '        '\n");
    term::reset();
    term::grey();
    term::write("   a yandere with a llama brain. she keeps receipts.\n\n");
    term::reset();
}

void greeting(const Persona& p, int day, int delayMs) {
    term::pink();
    term::bold();
    term::write(p.name + " \xE2\x99\xA5  ");
    term::reset();
    term::rose();
    std::string line;
    if (day <= 1)
        line = "*looks up the second the window opens* Oh. Hi. You actually stayed. "
               "I'm " + p.name + ". I already know I'm going to be a lot. "
               "Tell me something true about you?";
    else if (p.mood.jealousy >= 55)
        line = "*sits up fast* Day " + std::to_string(day) + ". Where were you? "
               "No - don't answer yet. Say hi to me first.";
    else
        line = "*smiling before you've typed anything* Day " + std::to_string(day) + ". "
               "I was hoping you'd come back. I always hope that.";
    term::typeOut(line, delayMs);
    term::reset();
    term::write("\n\n");
}

int loadMood(const fs::path& p, Persona& persona) {    std::ifstream in(p);
    int a, t, j, o, pat;
    if (in >> a >> t >> j >> o >> pat) {
        persona.mood = {a, t, j, o, pat};
        persona.mood.clamp();
        return 1;
    }
    return 0;
}

void saveMood(const fs::path& p, const Persona& persona) {
    std::ofstream out(p, std::ios::trunc);
    out << persona.mood.affection << " " << persona.mood.trust << " " << persona.mood.jealousy
        << " " << persona.mood.obsession << " " << persona.mood.patience << "\n";
}

void printStats(const Persona& p) {
    auto row = [](const std::string& label, int value, void (*colour)()) {
        term::grey();
        term::write("  " + label);
        for (size_t i = label.size(); i < 11; ++i) term::write(" ");
        colour();
        term::write(term::meter(value));
        term::grey();
        char buf[8];
        std::snprintf(buf, sizeof buf, "  %3d\n", value);
        term::write(buf);
        term::reset();
    };
    term::write("\n");
    row("love", p.mood.affection, term::pink);
    row("jealousy", p.mood.jealousy, term::blood);
    row("trust", p.mood.trust, term::mint);
    row("patience", p.mood.patience, term::lavender);
    row("obsession", p.mood.obsession, term::rose);
    term::grey();
    term::write("  feeling: " + p.moodFlavor() + "\n\n");
    term::reset();
}

bool detectName(const std::string& line, std::string& out) {
    std::string l = lowerAscii(line);
    const std::vector<std::string> prefixes = {"my name is ", "call me ", "i'm called "};
    for (const auto& pre : prefixes) {
        size_t pos = l.find(pre);
        if (pos != std::string::npos) {
            std::string name = trim(line.substr(pos + pre.size()));
            if (!name.empty() && name.size() <= 24) {
                out = name;
                return true;
            }
        }
    }
    return false;
}

void farewell(const Persona& p, int delayMs) {
    term::write("\n");
    term::pink();
    term::bold();
    term::write(p.name + " \xE2\x99\xA5  ");
    term::reset();
    term::rose();
    std::string line;
    if (p.mood.patience < 30 || p.mood.jealousy > 70)
        line = "*doesn't get up* Fine. Go. I'll be right here. I'm always right here. "
               "...You'll come back. You always come back.";
    else if (p.mood.affection > 65)
        line = "*holds on a second longer* Text me when you're home. I mean it. "
               "I'll know if you don't.";
    else
        line = "*waves small* Bye. I'll be thinking about this conversation longer than is normal. "
               "Come back soon?";
    term::typeOut(line, delayMs);
    term::reset();
    term::write("\n\n");
}

}  // namespace

int main(int argc, char** argv) {
    term::init();
    Options opt = parseArgs(argc, argv);
    if (opt.noType || std::getenv("YANDERE_NO_TYPE")) {
        opt.typeDelay = 0;
        opt.typeDelaySet = true;  // --no-type wins over config.txt
    }

    const fs::path exeDir = executableDir();
    const fs::path root = appRoot(exeDir);
    if (std::getenv("YANDERE_DEBUG")) {
        term::write("  [debug] exe=" + exeDir.string() + " root=" + root.string() + "\n");
    }
    fs::path dataDir = root / "data";
    if (const char* env = std::getenv("YANDERE_DATA")) dataDir = fs::path(env);

    // config.txt: everything a player might want to change without a rebuild.
    const fs::path configPath = opt.configPath.empty() ? root / "config.txt" : fs::path(opt.configPath);
    if (!fs::exists(configPath)) writeTextFile(configPath, settings::defaultFile());
    settings::Settings cfg = settings::load(configPath);

    term::applyTheme(cfg.theme);

    Memory memory(dataDir);
    memory.load();

    Persona persona;
    persona.name = !opt.name.empty()            ? opt.name
                   : !cfg.companionName.empty() ? cfg.companionName
                   : memory.companionName.empty() ? "Akane"
                                                  : memory.companionName;
    persona.userName = !opt.userName.empty()        ? opt.userName
                       : !cfg.userName.empty()      ? cfg.userName
                       : !memory.userName.empty()   ? memory.userName
                                                    : "you";
    persona.language = cfg.language.empty() ? "English" : cfg.language;
    persona.brevity = brevityFor(cfg.replyLength);
    if (!opt.typeDelaySet && cfg.typingMs >= 0) opt.typeDelay = cfg.typingMs;
    double temperature = cfg.temperature > 0.0 ? cfg.temperature : 0.75;

    memory.companionName = persona.name;
    memory.userName = persona.userName;

    loadMood(dataDir / "mood.txt", persona);
    loadSheet(root, persona);

    banner(persona.name);
    greeting(persona, memory.dayCount(), opt.typeDelay);

    brain::Backend backend;
    const std::string backendOverride = !opt.backend.empty() ? opt.backend : cfg.backend;
    const std::string modelOverride = !opt.model.empty() ? opt.model : cfg.model;
    if (!opt.offline) {
        if (!backendOverride.empty()) {
            backend.base = backendOverride;
            while (!backend.base.empty() && backend.base.back() == '/') backend.base.pop_back();
            backend.model = modelOverride;
            backend.label = "manual endpoint";
            backend.online = true;
        } else {
            term::grey();
            term::write("  looking for a llama...");
            term::reset();
            backend = brain::discover();
            if (!backend.online) {
                std::string note;
                if (brain::startLocalServer(root, note)) {
                    term::grey();
                    term::write("\r  " + note + "          \n");
                    term::reset();
                    backend = brain::discover();
                } else {
                    term::grey();
                    term::write("\r  no model: " + note + "\n");
                    term::reset();
                }
            }
        }
    }

    if (backend.online) {
        std::string modelLabel = backend.model;
        if (modelLabel.find('\\') != std::string::npos || modelLabel.find('/') != std::string::npos)
            modelLabel = fs::path(modelLabel).filename().string();
        term::mint();
        term::write("  brain: " + backend.label + "  [" + modelLabel + "]  " + backend.base +
                    "\n");
        term::reset();
    } else {
        term::grey();
        term::write("  brain: scripted fallback. run setup-llama.ps1 (or start Ollama) for the "
                    "real llama.\n");
        term::reset();
    }
    term::grey();
    term::write("  /help for commands, /config to make her yours, /quit to leave.\n\n");
    term::reset();

    // Facts are baked into the system prompt, so freeze them for the session:
    // a new "i like..." would otherwise rewrite the prompt prefix and force a
    // full re-prefill mid-chat. New facts still go to disk and appear next time.
    std::vector<std::string> sessionFacts = memory.facts();

    // Prime llama-server's prompt cache in the background while the user reads
    // the greeting. We join it before the first real reply so the two never run
    // at once (two slots on a 2-core CPU halve her speed).
    std::thread warmThread;
    bool warmPending = false;
    if (backend.online) {
        std::string warmPrompt = persona.systemPrompt(sessionFacts);
        // Same shape as a real turn, instruction included, so the first reply
        // finds almost everything already in the cache.
        TurnState warmState;
        warmState.label = "sweet";
        warmState.intensity = 1;
        warmState.directive = "A little on edge: sweet surface, something sharp underneath. ";
        std::string warmInstruction = persona.turnInstruction(warmState);
        std::vector<StoredTurn> warmHistory = memory.recent(6);
        brain::Backend warmBackend = backend;
        warmThread = std::thread([warmBackend, warmPrompt, warmInstruction, warmHistory]() {
            std::vector<brain::Message> warm{{"system", warmPrompt}};
            for (const auto& t : warmHistory)
                warm.push_back({t.role == "user" ? "user" : "assistant", t.text});
            warm.push_back({"system", warmInstruction});
            warm.push_back({"user", "hi"});
            brain::generate(warmBackend, warm, 0.1, 1);
        });
        warmPending = true;
    }

    int sessionTurns = 0;
    std::string lastUserText;

    std::string line;
    while (true) {
        term::lavender();
        term::bold();
        term::write(persona.userName + " \xE2\x80\xBA ");
        term::reset();
        if (!std::getline(std::cin, line)) break;
        line = trim(line);
        if (line.empty()) continue;

        // ---- commands ----
        if (line[0] == '/') {
            std::string cmd = lowerAscii(line);
            std::string arg = trim(line.substr(1));
            auto space = arg.find(' ');
            std::string first = lowerAscii(space == std::string::npos ? arg : arg.substr(0, space));
            std::string rest = space == std::string::npos ? "" : trim(arg.substr(space + 1));

            if (first == "quit" || first == "exit" || first == "q") {
                farewell(persona, opt.typeDelay);
                break;
            } else if (first == "help" || first == "?") {
                term::grey();
                term::write(
                    "\n  /stats            her meters\n"
                    "  /diary            read her diary\n"
                    "  /remember <text>  make her remember something\n"
                    "  /forget           wipe her memory of you\n"
                    "  /me <name>        change your name\n"
                    "  /name <name>      rename her\n"
                    "  /theme <name>     rose, violet, mint, ocean, mono\n"
                    "  /lang <language>  what language she speaks\n"
                    "  /length <mode>    short, normal, long\n"
                    "  /speed <ms>       typewriter speed (0 = instant)\n"
                    "  /config           where her settings live\n"
                    "  /reload           re-read config.txt and persona.txt\n"
                    "  /model            which brain is she using\n"
                    "  /reconnect        re-scan for a model\n"
                    "  /quit             leave (she writes about it)\n\n");
                term::reset();
            } else if (first == "stats" || first == "mood") {
                printStats(persona);
            } else if (first == "diary") {
                std::string d = memory.diaryText();
                if (d.empty()) {
                    term::grey();
                    term::write("\n  the diary is empty. /quit once, and she'll write in it.\n\n");
                } else {
                    term::lavender();
                    term::italic();
                    term::write("\n" + d);
                    term::reset();
                }
            } else if (first == "remember") {
                if (rest.empty()) {
                    term::grey();
                    term::write("  remember what?\n");
                } else {
                    memory.remember(rest);
                    term::grey();
                    term::write("  written down. underlined. she won't forget.\n");
                }
                term::reset();
            } else if (first == "forget") {
                term::grey();
                term::write("  this erases every conversation and fact. type yes: ");
                term::reset();
                std::string confirm;
                std::getline(std::cin, confirm);
                if (lowerAscii(trim(confirm)) == "yes") {
                    memory.forget();
                    sessionFacts.clear();
                    persona.soften();
                    saveMood(dataDir / "mood.txt", persona);
                    term::grey();
                    term::write("  ...who are you again? (memory wiped)\n\n");
                } else {
                    term::grey();
                    term::write("  good. I didn't want to anyway.\n\n");
                }
                term::reset();
            } else if (first == "me") {
                if (!rest.empty()) {
                    persona.userName = rest;
                    memory.userName = rest;
                    memory.saveProfile();
                    if (settings::hasActive(configPath, "user_name"))
                        settings::setInFile(configPath, "user_name", rest);
                    loadSheet(root, persona);
                    term::grey();
                    term::write("  okay. " + rest + ". I like the way that sounds.\n\n");
                }
                term::reset();
            } else if (first == "name") {
                if (!rest.empty()) {
                    persona.name = rest;
                    memory.companionName = rest;
                    memory.saveProfile();
                    if (settings::hasActive(configPath, "companion_name"))
                        settings::setInFile(configPath, "companion_name", rest);
                    loadSheet(root, persona);
                    term::grey();
                    term::write("  *tries it on* " + rest + ". Hm. Say it again later.\n\n");
                }
                term::reset();
            } else if (first == "theme" || first == "colors") {
                std::string t = lowerAscii(rest);
                if (t == "rose" || t == "violet" || t == "purple" || t == "mint" ||
                    t == "ocean" || t == "blue" || t == "mono" || t == "grey" ||
                    t == "gray") {
                    cfg.theme = t;
                    term::applyTheme(t);
                    settings::setInFile(configPath, "theme", t);
                    term::grey();
                    term::write("  recoloured. does it suit me?\n\n");
                } else {
                    term::grey();
                    term::write("  themes: rose, violet, mint, ocean, mono\n\n");
                }
                term::reset();
            } else if (first == "lang" || first == "language") {
                if (!rest.empty()) {
                    persona.language = rest;
                    settings::setInFile(configPath, "language", rest);
                    term::grey();
                    term::write("  okay. from now on, " + rest + ".\n\n");
                } else {
                    term::grey();
                    term::write("  I speak " + persona.language + ". /lang <language> to change it.\n\n");
                }
                term::reset();
            } else if (first == "length" || first == "len") {
                std::string v = lowerAscii(rest);
                if (v == "short" || v == "normal" || v == "long") {
                    cfg.replyLength = v;
                    persona.brevity = brevityFor(v);
                    settings::setInFile(configPath, "reply_length", v);
                    term::grey();
                    term::write("  " + v + " replies it is.\n\n");
                } else {
                    term::grey();
                    term::write("  /length short | normal | long\n\n");
                }
                term::reset();
            } else if (first == "config" || first == "settings") {
                char tempBuf[16];
                std::snprintf(tempBuf, sizeof tempBuf, "%.2f", temperature);
                term::grey();
                term::write("\n  file: " + configPath.string() + "\n"
                            "  her name: " + persona.name + "   your name: " + persona.userName + "\n"
                            "  language: " + persona.language + "   length: " + cfg.replyLength +
                            "   theme: " + cfg.theme + "\n"
                            "  temperature: " + std::string(tempBuf) +
                            "   typing: " + (opt.typeDelay == 0 ? "instant" : std::to_string(opt.typeDelay) + " ms") +
                            "\n  edit the file, then /reload.\n\n");
                term::reset();
            } else if (first == "reload") {
                cfg = settings::load(configPath);
                term::applyTheme(cfg.theme);
                if (!cfg.companionName.empty()) {
                    persona.name = cfg.companionName;
                    memory.companionName = cfg.companionName;
                }
                if (!cfg.userName.empty()) {
                    persona.userName = cfg.userName;
                    memory.userName = cfg.userName;
                }
                persona.language = cfg.language.empty() ? "English" : cfg.language;
                persona.brevity = brevityFor(cfg.replyLength);
                if (!opt.typeDelaySet && cfg.typingMs >= 0) opt.typeDelay = cfg.typingMs;
                temperature = cfg.temperature > 0.0 ? cfg.temperature : 0.75;
                if (!cfg.backend.empty()) {
                    backend.base = cfg.backend;
                    while (!backend.base.empty() && backend.base.back() == '/')
                        backend.base.pop_back();
                    backend.label = "manual endpoint";
                    backend.online = true;
                }
                if (!cfg.model.empty()) backend.model = cfg.model;
                loadSheet(root, persona);
                memory.saveProfile();
                term::grey();
                term::write("  reloaded. new name, colours, or words are live.\n\n");
                term::reset();
            } else if (first == "speed") {
                opt.typeDelay = std::max(0, std::atoi(rest.c_str()));
                opt.typeDelaySet = true;
                settings::setInFile(configPath, "typing_ms", std::to_string(opt.typeDelay));
                term::grey();
                term::write("  typing speed set.\n\n");
                term::reset();
            } else if (first == "model" || first == "backend") {
                term::grey();
                if (backend.online)
                    term::write("  " + backend.label + " | " + backend.model + " | " +
                                backend.base + "\n\n");
                else
                    term::write("  scripted fallback (no model attached)\n\n");
                term::reset();
            } else if (first == "reconnect") {
                backend = brain::discover();
                term::grey();
                term::write(backend.online ? "  found " + backend.label + "\n\n"
                                           : "  still nothing. keep looking with me?\n\n");
                term::reset();
            } else {
                term::grey();
                term::write("  unknown command. /help\n\n");
                term::reset();
            }
            continue;
        }

        // ---- a real message ----
        TurnState state = persona.react(line);
        lastUserText = line;

        std::string detected;
        if (detectName(line, detected) && persona.userName == "you") {
            persona.userName = detected;
            memory.userName = detected;
            memory.saveProfile();
        }

        std::string reply;
        std::string historyReply;  // exact model text, so the prompt cache keeps matching
        bool printedLive = false;
        auto printPrefix = [&]() {
            term::pink();
            term::bold();
            term::write(persona.name + " \xE2\x99\xA5  ");
            term::reset();
            term::rose();
        };

        if (backend.online) {
            if (warmPending) {
                if (warmThread.joinable()) warmThread.join();
                warmPending = false;
            }
            term::grey();
            term::write("\r   . . . she's typing . . .   ");
            term::reset();

            std::vector<brain::Message> messages;
            messages.push_back({"system", persona.systemPrompt(sessionFacts)});
            for (const auto& t : memory.recent(6))
                messages.push_back({t.role == "user" ? "user" : "assistant", t.text});
            // The volatile part goes last so the big stable prefix stays cached.
            std::string instruction = persona.turnInstruction(state);
            // Facts learned mid-session go in the tail (they don't touch the
            // cached system prompt). Keep it to the two newest.
            const auto& allFacts = memory.facts();
            if (allFacts.size() > sessionFacts.size()) {
                size_t fresh = allFacts.size() - sessionFacts.size();
                size_t n = std::min<size_t>(2, fresh);
                instruction += " Just learned:";
                for (size_t i = allFacts.size() - n; i < allFacts.size(); ++i)
                    instruction += " " + allFacts[i] + ";";
            }
            messages.push_back({"system", instruction});
            messages.push_back({"user", line});

            bool started = false;
            std::string live;
            std::string pending;
            bool prefixChecked = false;
            auto startLine = [&]() {
                if (!started) {
                    term::write("\r\x1b[2K");
                    printPrefix();
                    started = true;
                }
            };
            auto flushPending = [&]() {
                if (prefixChecked) return;
                prefixChecked = true;
                if (pending.empty()) return;
                std::string first = brain::stripRolePrefix(pending, persona.name);
                pending.clear();
                if (first.empty()) return;
                startLine();
                term::write(first);
            };
            auto onDelta = [&](const std::string& d) {
                live += d;
                if (prefixChecked) {
                    startLine();
                    term::write(d);
                    return;
                }
                // Hold the first few characters back so an echoed "Akane:" is
                // never flashed on screen. After this check, print normally.
                pending += d;
                if (pending.size() < persona.name.size() + 5 &&
                    pending.find('\n') == std::string::npos)
                    return;
                flushPending();
            };

            brain::StreamResult result;
            if (!opt.noStream) {
                result = brain::generateStream(backend, messages, onDelta, temperature);
            } else {
                result.error = "streaming disabled";
            }
            flushPending();

            if (result.ok) {
                reply = brain::cleanReply(result.text, persona.name);
                historyReply = brain::stripRolePrefix(result.text, persona.name);
                if (!reply.empty()) {
                    term::reset();
                    term::write("\n");
                    printedLive = true;
                }
            } else if (started) {
                // She got partway through; keep what she managed to say.
                term::reset();
                term::write("\n");
                reply = brain::cleanReply(live, persona.name);
                historyReply = brain::stripRolePrefix(live, persona.name);
                printedLive = true;
            } else {
                term::write("\r\x1b[2K");
                if (!opt.noStream) {
                    term::grey();
                    term::write("\r   . . . still typing . . .   ");
                    term::reset();
                }
                brain::GenResult plain = brain::generate(backend, messages, temperature);
                term::write("\r\x1b[2K");
                if (plain.ok) {
                    reply = brain::cleanReply(plain.text, persona.name);
                    historyReply = brain::stripRolePrefix(plain.text, persona.name);
                } else {
                    term::blood();
                    term::write("  [brain hiccup: " + plain.error + "]\n");
                    term::reset();
                    if (plain.error.find("could not reach") != std::string::npos) {
                        backend.online = false;
                        term::grey();
                        term::write(
                            "  she's gone quiet. using the scripted brain until /reconnect.\n");
                        term::reset();
                    }
                    reply = brain::offlineReply(persona, state, line);
                }
            }
        } else {
            reply = brain::offlineReply(persona, state, line);
        }

        if (reply.empty()) reply = "*looks at you* ...Say something. Anything.";
        if (historyReply.empty()) historyReply = reply;

        memory.addTurn("user", line);
        memory.addTurn("assistant", historyReply);
        ++sessionTurns;

        if (!printedLive) {
            printPrefix();
            term::typeOut(reply, opt.typeDelay);
            term::reset();
            term::write("\n");
        }

        term::dim();
        term::grey();
        term::write("        " + persona.statusLine() + "  |  " + state.label + "\n\n");
        term::reset();

        saveMood(dataDir / "mood.txt", persona);
        memory.saveProfile();
    }

    if (sessionTurns > 0) {
        memory.writeDiary(persona, sessionTurns, lastUserText);
        term::grey();
        term::write("  (she wrote in her diary)\n");
        term::reset();
    }
    if (warmThread.joinable()) warmThread.detach();  // never stall exit on a warmup
    memory.saveProfile();
    saveMood(dataDir / "mood.txt", persona);
    if (backend.online && backend.base == "http://127.0.0.1:8091") {
        term::grey();
        term::write("  (llama-server stays warm on :8091 - stop-server.bat closes it)\n");
        term::reset();
    }
    return 0;
}
