// SPDX-License-Identifier: GPL-2.0-or-later
// What the game's own log says about a run, as it grows and at its end: how far it came, what went wrong, how fast it was; and how it ended, in one
// sentence for the player. The texts it looks for are those of tools/ps4_setup/d1-native-run.py (MILESTONES, TROUBLE), and
// tests/test_own_launcher.py holds the two against each other. No Windows code: tests/runlog_selftest.cpp.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace app::runlog {

enum Reached { kNetwork, kGraphics, kServers, kPicture, kTitle, kOrbit, kHeadset, kStereoSeen, kReachedCount };

struct Mark {
    int what;
    const char* name;                 // d1-native-run.py's
    const char* has[2];               // one of these
    const wchar_t* now;               // what the player reads while it is the last thing that happened
};
inline constexpr Mark kMarks[] = {
    {kNetwork, "private network", {"D1 contained network: 10.77.0.2 -> 127.77.0.2"}, L"The game has its private network."},
    {kGraphics, "graphics", {": Vulkan ready"}, L"The graphics card is ready."},
    {kServers, "servers", {"[shadnet] signed in"}, L"Signed in to the servers on this PC."},
    {kPicture, "first picture", {"[vk] first frame drawn by the renderer is on screen"}, L"The first picture is there."},
    {kTitle, "title", {"Entering state 'bootflow:start'", "Entering state 'bootflow:intro_screen_display'"}, L"The title screen."},
    {kOrbit, "orbit", {"Entering state 'setup:orbit'"}, L"In orbit."},
    {kHeadset, "headset", {"[xr] the game's picture is on the headset's screen", "[xr] the headset is showing the game"}, L"The headset shows the game."},
    {kStereoSeen, "stereo", {"[xr] the game is in stereo in the headset"}, L"In 3D in the headset."},
};

struct Trouble {
    const char* name;                 // d1-native-run.py's
    const char* has;
    const wchar_t* says;
};
inline constexpr Trouble kTroubles[] = {
    {"the graphics card stopped", "the graphics card stopped responding", L"The graphics card stopped answering."},
    {"the game stopped itself", "halt information", L"The game stopped itself."},
    {"the camera hooks don't fit this game", "[interp] disabled", L"In-between pictures were off: the game's code is not what they expect."},
    {"no stereo", "[vr] no stereo", L"There was no 3D: the game stayed on the flat screen."},
    {"no VR", "[xr] no VR", L"The headset was not used."},
};

inline bool Has(std::string_view text, const char* what) { return what && text.find(what) != std::string_view::npos; }

class Reader {
public:
    bool reached[kReachedCount] = {};
    int last = -1;                    // the newest of them
    std::vector<int> trouble;         // which of kTroubles, in the order they came
    std::string noVr;                 // the reason the game gave for it, as it wrote it
    bool inTurn = false;              // both eyes at once were wanted, and this graphics card cannot
    double slowest = 0, sum = 0;
    int readings = 0;
    bool inWorld = false;             // in an activity just now
    uint64_t bytes = 0;

    // The next piece of the log, wherever it is cut.
    void Take(std::string_view piece) {
        bytes += piece.size();
        rest_ += piece;
        size_t from = 0;
        for (size_t end; (end = rest_.find('\n', from)) != std::string::npos; from = end + 1) Line(std::string_view(rest_).substr(from, end - from));
        rest_.erase(0, from);
        if (rest_.size() > 65536) rest_.clear();  // no line of the game's is that long
    }
    void End() {
        if (!rest_.empty()) Line(rest_);
        rest_.clear();
    }
    double Average() const { return readings ? sum / readings : 0; }

private:
    void Line(std::string_view line) {
        if (line.substr(0, 6) == "[auto]") return;  // a script's own lines quote the texts it waits for
        for (const Mark& m : kMarks) {
            if (reached[m.what] || !(Has(line, m.has[0]) || Has(line, m.has[1]))) continue;
            if (m.what == kGraphics && !Has(line, "[vk] ")) continue;
            reached[m.what] = true, last = m.what;
        }
        for (int i = 0; i < static_cast<int>(std::size(kTroubles)); ++i) {
            if (!Has(line, kTroubles[i].has)) continue;
            bool have = false;
            for (const int t : trouble) have = have || t == i;
            if (!have) trouble.push_back(i);
        }
        if (const size_t at = line.find("[xr] no VR"); at != std::string_view::npos && noVr.empty()) {
            std::string_view why = line.substr(at + 10);
            if (const size_t colon = why.find(": "); colon != std::string_view::npos) why.remove_prefix(colon + 2);
            noVr = why.substr(0, 200);
            while (!noVr.empty() && static_cast<unsigned char>(noVr.back()) <= ' ') noVr.pop_back();
        }
        inTurn = inTurn || Has(line, "[vr] D1_VR=3 is not possible here");
        if (const size_t at = line.find("Entering state '"); at != std::string_view::npos) inWorld = Has(line.substr(at), "'activity:in_world'");
        if (const size_t at = line.find("[rate] last "); at != std::string_view::npos) {
            const size_t colon = line.find(" s: ", at), unit = line.find(" frames/s", at);
            if (colon != std::string_view::npos && unit != std::string_view::npos && unit > colon) {
                const double fps = std::strtod(std::string(line.substr(colon + 4, unit - colon - 4)).c_str(), nullptr);
                slowest = readings ? (fps < slowest ? fps : slowest) : fps, sum += fps, ++readings;
            }
        }
    }
    std::string rest_;
};

// --- How it ended --------------------------------------------------------------------------------------------------------------------------

enum class End {
    Running,
    Refused,     // the start itself said no: nothing ran, or the game never came up
    Closed,      // the player closed it, or it left in order
    Stopped,     // by this launcher, because the player asked
    Crashed,
    NoPicture,   // gone before its first picture
    Lost,        // nobody wrote its end: the start script, our own watch or the PC went down
};
inline constexpr const char* kEndName[] = {"running", "refused", "closed", "stopped", "crashed", "no-picture", "lost"};
inline const char* Name(End e) { return kEndName[static_cast<int>(e)]; }

struct Facts {
    bool ended = false;          // the start script wrote its receipt
    bool started = false;        // the start script let the game run
    bool asked = false;          // the player pressed Stop
    bool haveCode = false;       // the game's exit code is known, and it ended by itself
    uint32_t code = 0;
    uint64_t ranMs = 0;
    std::string refusal;         // the start script's reason, if it refused
};

inline End Judge(const Facts& f, const Reader& log) {
    if (!f.started) return End::Refused;
    if (f.asked) return End::Stopped;
    if (!f.ended && f.refusal.empty()) return End::Lost;
    if (f.haveCode && f.code != 0) return log.reached[kPicture] ? End::Crashed : End::NoPicture;
    if (!log.reached[kPicture]) return f.refusal.empty() ? End::NoPicture : End::Refused;
    return End::Closed;
}
inline bool Bad(End e) { return e == End::Refused || e == End::Crashed || e == End::NoPicture || e == End::Lost; }

inline std::wstring Widen(std::string_view text) {  // plain letters; anything else as a point
    std::wstring out;
    for (const char c : text) out += c >= ' ' && c < 127 ? static_cast<wchar_t>(c) : L'.';
    return out;
}
inline std::wstring Time(uint64_t ms) {
    const uint64_t s = (ms + 500) / 1000;
    if (s < 90) return std::to_wstring(s) + (s == 1 ? L" second" : L" seconds");
    return std::to_wstring((s + 30) / 60) + L" minutes";
}

// Why the start said no, in the player's words. The scripts' own texts are for the emulator's players and name things that are not here.
inline std::wstring WhyNot(std::string_view text) {
    struct Known {
        const char* has;
        const wchar_t* says;
    };
    static constexpr Known kKnown[] = {
        {"own game or servers are still running", L"An earlier session of this copy is still ending. Wait a few seconds, then try again."},
        {"a lab run is active", L"Another session is running on this PC. End it first."},
        {"server ports already in use", L"Another program uses the addresses the servers need. The System page names it."},
        {"an emulator is already running", L"The game is running already."},
        {"emulator log line", L"The game did not come up on its private network, so it was stopped."},
        {"emulator did not start", L"Windows did not start the game's runner. A virus scanner may hold it back."},
        {"did not confirm the contained network", L"The game did not come up on its private network, so it was stopped."},
        {"before it opened a window", L"The game ended before its window opened."},
        {"D1_GAME", L"The game's folder is not set. Choose it on Home."},
        {"manifest", L"What the servers read out of your game is missing or old. Press Prepare on the System page."},
        {"eboot", L"What the servers read out of your game is missing or old. Press Prepare on the System page."},
        {"MISSING", L"A file of the release is missing. The log says which."},
    };
    for (const Known& k : kKnown) {
        if (Has(text, k.has)) return k.says;
    }
    return L"The servers or the game did not start. The log says more.";
}

// One sentence, or two, for the player.
inline std::wstring Says(End e, const Facts& f, const Reader& log) {
    const std::wstring after = f.ranMs ? L" after " + Time(f.ranMs) : L"";
    std::wstring card;
    for (const int t : log.trouble) {
        if (t == 0) card = std::wstring(L" ") + kTroubles[t].says;
    }
    switch (e) {
        case End::Running: return L"The game is running.";
        case End::Refused: return WhyNot(f.refusal);
        case End::Closed: return L"The game closed normally" + after + L".";
        case End::Stopped: return L"You ended the session" + after + L".";
        case End::Crashed: return L"The game crashed" + after + L"." + card;
        case End::NoPicture: return L"The game ended before its first picture." + card;
        case End::Lost: return L"The session broke off: its start script, the launcher or the PC went down.";
    }
    return {};
}

// What is worth knowing though it ran: a headset was wanted and not used.
inline std::wstring Note(const Reader& log, int mode) {
    if (mode == 0) return {};
    if (!log.noVr.empty()) return L"The game ran on your monitor: " + Widen(log.noVr) + (log.noVr.back() == '.' ? L"" : L".");
    if (mode == 2 && log.reached[kHeadset] && !log.reached[kStereoSeen]) return L"The headset showed the flat screen, never 3D.";
    if (log.inTurn) return L"Your graphics card cannot draw both eyes at once: they took turns, which is more work for it.";
    return {};
}

// --- The record of a run: "name: value" lines (as the model's RunRecord.h) ----------------------------------------------------------------------

struct Record {
    std::map<std::string, std::string> values;
    std::string Get(const std::string& name) const {
        const auto at = values.find(name);
        return at == values.end() ? std::string() : at->second;
    }
    void Set(const std::string& name, std::string value) {
        for (char& c : value) {
            if (static_cast<unsigned char>(c) < 0x20) c = ' ';  // a value never breaks out of its line
        }
        values[name] = std::move(value);
    }
    std::string Text() const {
        std::string text = kHead;
        text += "\r\n";
        for (const auto& [name, value] : values) text += name + ": " + value + "\r\n";
        return text;
    }
    static constexpr const char* kHead = "session 1";
};
inline Record Parse(std::string_view text) {
    Record r;
    bool head = false;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (!head) {
            if (line != Record::kHead) return {};
            head = true;
            continue;
        }
        if (const size_t colon = line.find(": "); colon != std::string_view::npos) r.values[std::string(line.substr(0, colon))] = std::string(line.substr(colon + 2));
    }
    return r;
}

// What the window knows of the last session, or of the one that is on.
struct State {
    bool any = false;        // there has been one
    bool on = false;         // one is on now, starting or running
    bool running = false;    // the game is up (its first picture was there)
    bool bad = false;        // the last one ended as it should not
    bool reported = false;   // and a report was made since
    std::wstring step;       // while it starts: what it does now
    std::wstring says, note; // when it is over: how it ended; what is worth knowing
    std::wstring when, name;
    std::wstring run;        // the run's folder
};

}  // namespace app::runlog
