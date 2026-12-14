#include "memory.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <set>
#include <sstream>

#include "json.h"

namespace fs = std::filesystem;

namespace {

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

bool startsWithICase(const std::string& s, const std::string& prefix) {
    if (s.size() < prefix.size()) return false;
    for (size_t i = 0; i < prefix.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(s[i])) !=
            std::tolower(static_cast<unsigned char>(prefix[i])))
            return false;
    return true;
}

std::string readAll(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// Content words used for long-term recall. Short and extremely common words
// are dropped so "i was with a friend today" matches on "friend".
std::vector<std::string> keywords(const std::string& text) {
    static const std::set<std::string> stop = {
        "the",   "and",   "but",   "for",   "are",   "was",   "were",  "you",
        "your",  "yours", "him",   "his",   "she",   "her",   "hers",  "they",
        "them",  "this",  "that",  "these", "those", "with",  "have",  "has",
        "had",   "not",   "what",  "when",  "where", "who",   "why",   "how",
        "just",  "really","very",  "too",   "can",   "could", "would", "should",
        "will",  "going", "gonna", "about", "from",  "into",  "over",  "under",
        "again", "still", "ever",  "never", "always","something","anything",
        "nothing","thing", "things","today", "tonight","yesterday","tomorrow",
        "okay",  "yeah",  "yes",   "well",  "know",  "think", "said",  "say",
        "tell",  "told",  "want",  "need",  "make",  "made",  "get",   "got",
        "did",   "does",  "doing", "there", "here",  "then",  "than",  "now"};
    std::vector<std::string> out;
    std::string cur;
    auto flush = [&]() {
        if (cur.size() >= 3 && !stop.count(cur)) out.push_back(cur);
        cur.clear();
    };
    for (unsigned char c : text) {
        if (std::isalnum(c)) {
            cur += static_cast<char>(std::tolower(c));
        } else {
            flush();
        }
    }
    flush();
    // One copy of each word is enough; repetition should not inflate a match.
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

}  // namespace

Memory::Memory(fs::path dir) : dir_(std::move(dir)) {}

std::string Memory::today() {
    std::time_t t = std::time(nullptr);
    std::tm* tm = std::localtime(&t);
    if (!tm) return "1970-01-01";
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d", tm);
    return buf;
}

bool Memory::load() {
    std::error_code ec;
    fs::create_directories(dir_, ec);
    if (ec) return false;

    // profile.txt
    std::ifstream prof(dir_ / "profile.txt");
    std::string line;
    while (std::getline(prof, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = trim(line.substr(0, eq));
        std::string v = trim(line.substr(eq + 1));
        if (k == "companion_name") companionName = v;
        else if (k == "user_name") userName = v;
        else if (k == "day") dayCount_ = std::max(1, std::atoi(v.c_str()));
        else if (k == "last_seen") lastSeen = v;
    }
    // A new day (or the first launch) advances the diary.
    if (!lastSeen.empty() && lastSeen != today()) ++dayCount_;

    // memories.jsonl
    std::ifstream mem(dir_ / "memories.jsonl");
    while (std::getline(mem, line)) {
        std::string role, text;
        if (json::getString(line, "role", role) && json::getString(line, "text", text))
            turns_.push_back({role, text});
    }
    if (turns_.size() > 4000) turns_.erase(turns_.begin(), turns_.end() - 4000);

    // facts.txt
    std::ifstream facts(dir_ / "facts.txt");
    while (std::getline(facts, line)) {
        line = trim(line);
        if (!line.empty()) facts_.push_back(line);
    }
    return true;
}

void Memory::saveProfile() {
    std::error_code ec;
    fs::create_directories(dir_, ec);
    std::ofstream out(dir_ / "profile.txt", std::ios::trunc);
    out << "# " << companionName << "'s side of things\n";
    out << "companion_name=" << companionName << "\n";
    out << "user_name=" << userName << "\n";
    out << "day=" << dayCount_ << "\n";
    out << "last_seen=" << today() << "\n";
}

void Memory::addTurn(const std::string& role, const std::string& text) {
    turns_.push_back({role, text});
    std::ofstream out(dir_ / "memories.jsonl", std::ios::app | std::ios::binary);
    if (out) {
        out << "{\"role\":\"" << json::escape(role) << "\",\"text\":\"" << json::escape(text)
            << "\"}\n";
    }
    if (role == "user") extractFact(text);
}

std::vector<StoredTurn> Memory::recent(size_t maxTurns) const {
    if (turns_.size() <= maxTurns) return turns_;
    return std::vector<StoredTurn>(turns_.end() - static_cast<long>(maxTurns), turns_.end());
}

std::vector<StoredTurn> Memory::relevant(const std::string& query, size_t maxTurns,
                                         size_t skipRecent) const {
    if (maxTurns == 0 || turns_.empty()) return {};
    const std::vector<std::string> q = keywords(query);
    if (q.empty()) return {};
    const std::set<std::string> wanted(q.begin(), q.end());

    struct Hit {
        size_t index;
        int score;
    };
    std::vector<Hit> hits;
    const size_t end =
        turns_.size() > skipRecent ? turns_.size() - skipRecent : 0;
    for (size_t i = 0; i < end; ++i) {
        if (turns_[i].role != "user") continue;  // things he actually told her
        int score = 0;
        for (const auto& w : keywords(turns_[i].text))
            if (wanted.count(w)) ++score;
        if (score > 0) hits.push_back({i, score});
    }

    std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) {
        if (a.score != b.score) return a.score > b.score;
        return a.index > b.index;  // newer wins ties
    });
    if (hits.size() > maxTurns) hits.resize(maxTurns);
    std::sort(hits.begin(), hits.end(),
              [](const Hit& a, const Hit& b) { return a.index < b.index; });

    std::vector<StoredTurn> out;
    out.reserve(hits.size());
    for (const auto& h : hits) out.push_back(turns_[h.index]);
    return out;
}

std::string Memory::lastDiaryEntry(size_t maxBytes) const {
    std::string all = readAll(dir_ / "diary.txt");
    while (!all.empty() && std::isspace(static_cast<unsigned char>(all.back())))
        all.pop_back();
    if (all.empty()) return "";
    const size_t sep = all.rfind("\n\n");
    std::string last = sep == std::string::npos ? all : all.substr(sep + 2);
    if (last.size() > maxBytes) last = last.substr(0, maxBytes - 3) + "...";
    return last;
}

void Memory::extractFact(const std::string& userText) {
    // She only writes down the things that feel like they matter.
    const std::string text = trim(userText);
    if (text.size() < 8) return;
    const std::vector<std::string> markers = {
        "i'm ", "i am ", "my name", "my birthday", "my favorite", "my favourite",
        "i work", "i study", "i live", "i like", "i love", "i hate", "i have ",
        "i want", "i miss", "remember", "call me"};
    bool interesting = false;
    for (const auto& m : markers)
        if (startsWithICase(text, m)) interesting = true;
    // "my cat is named Miso", "my sister lives in Osaka", etc.
    if (!interesting && startsWithICase(text, "my ") && text.size() >= 12) interesting = true;
    if (!interesting) return;

    std::string fact = text.size() > 120 ? text.substr(0, 117) + "..." : text;
    for (const auto& f : facts_)
        if (f == fact) return;
    if (facts_.size() >= 14) facts_.erase(facts_.begin());
    facts_.push_back(fact);
    std::ofstream out(dir_ / "facts.txt", std::ios::app | std::ios::binary);
    if (out) out << fact << "\n";
}

void Memory::remember(const std::string& fact) {
    if (fact.empty()) return;
    if (facts_.size() >= 14) facts_.erase(facts_.begin());
    facts_.push_back(fact);
    std::ofstream out(dir_ / "facts.txt", std::ios::app | std::ios::binary);
    if (out) out << fact << "\n";
}

void Memory::forget() {
    turns_.clear();
    facts_.clear();
    std::error_code ec;
    fs::remove(dir_ / "memories.jsonl", ec);
    fs::remove(dir_ / "facts.txt", ec);
}

void Memory::writeDiary(const Persona& persona, int sessionTurns, const std::string& daySummary) {
    std::time_t t = std::time(nullptr);
    std::tm* tm = std::localtime(&t);
    std::tm fallback{};
    char stamp[32];
    std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M", tm ? tm : &fallback);

    std::ofstream out(dir_ / "diary.txt", std::ios::app | std::ios::binary);
    if (!out) return;

    out << stamp << "  -  day " << dayCount_ << "\n";
    out << "We talked for " << sessionTurns << " messages today. ";
    if (persona.mood.jealousy >= 60)
        out << "I got jealous. I know I shouldn't. I wrote it down anyway.";
    else if (persona.mood.affection >= 65)
        out << "He was sweet. I reread everything twice.";
    else
        out << "Nothing bad happened, which is somehow worse.";
    out << "\n";
    if (!daySummary.empty()) out << "I keep thinking about: " << daySummary << "\n";
    out << "Love, " << persona.name << "\n\n";
}

std::string Memory::diaryText(size_t maxBytes) const {
    std::string all = readAll(dir_ / "diary.txt");
    if (all.size() > maxBytes) all = all.substr(all.size() - maxBytes);
    return all;
}
