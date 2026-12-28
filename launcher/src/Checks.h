// SPDX-License-Identifier: GPL-2.0-or-later
// Is everything ready for a start? Facts in, a list of checks out: each one ready, worth knowing, or a stop, one short sentence for the player and a
// button for it where there is one. Shown on the System page, the worst first; Home takes its big button from it (StandFrom). The facts come from
// Facts.cpp and, for the game's own files, from the release's own setup script (tools/ps4_setup/d1-tester-setup.ps1 -Json): it knows the pins of the
// build, and is asked, not written again. No Windows code: tests/checks_selftest.cpp.
//
// The idea (rules apart from the finding, the button beside the problem) and Runtime with its three readers are from RubiconVR (MIT, same author,
// ../LICENSE-MIT.txt), src/launcher/Preflight.h.
//
// About the game this says one thing only: choose the folder it is in. Not where one comes from, and nothing of what the script says about that.
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "Settings.h"
#include "kit/Json.h"
#include "kit/Page.h"

namespace app::checks {

enum class Degree { Ready, Wait, Note, Stop };                    // from good to bad
enum class Mend { None, Recheck, Browse, Prepare, Folder, Ask };  // what the button beside a check does
inline const wchar_t* Word(Mend m) {
    static constexpr const wchar_t* kWords[] = {L"", L"Recheck", L"Browse", L"Prepare", L"Folder", L"Ask"};
    return kWords[static_cast<int>(m)];
}

enum class Id { Game, Build, Prepared, Release, Servers, Ports, Session, Runtime, Headset, Players, Disk, Overlays };

struct Check {
    Id id;
    Degree degree;
    std::wstring name, line;
    Mend mend = Mend::None;
};

// --- The setup script's answer: one JSON object a line ------------------------------------------------------------------------------------------

struct Row {
    std::string id;
    bool ok = false;
    std::string detail;  // for the log and the report only: it names folders
};
inline std::vector<Row> ReadRows(std::string_view text) {
    std::vector<Row> rows;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        std::string line(text.substr(0, end));
        text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
        while (!line.empty() && static_cast<unsigned char>(line.back()) <= ' ') line.pop_back();
        if (line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);
        json::Value v;
        std::string error;
        if (line.empty() || line[0] != '{' || !json::Parse(line, &v, &error) || !v["check"].IsString()) continue;
        rows.push_back({v["check"].text, v["ok"].IsTrue(), v["detail"].text});
    }
    return rows;
}

// --- The headset's software (from the model) ------------------------------------------------------------------------------------------------------

struct Runtime {
    std::wstring json;       // the runtime Windows has set; empty: none
    bool jsonThere = false, libraryThere = false;
    std::wstring name;       // "Virtual Desktop"
    bool Whole() const { return !json.empty() && jsonThere && libraryThere; }
};
// "library_path" out of a runtime's json, with \\ and \/ read.
inline std::wstring LibraryPath(const std::wstring& json) {
    size_t at = json.find(L"\"library_path\"");
    if (at == std::wstring::npos) return {};
    at = json.find(L':', at + 14);
    if (at == std::wstring::npos) return {};
    at = json.find(L'"', at);
    if (at == std::wstring::npos) return {};
    std::wstring value;
    for (++at; at < json.size() && json[at] != L'"'; ++at) {
        if (json[at] == L'\\' && at + 1 < json.size()) ++at;
        value += json[at];
    }
    return at < json.size() ? value : std::wstring{};
}
// Its whole path: as written, or beside the json. Empty for a bare name with no folder: Windows searches for that one.
inline std::wstring LibraryFile(const std::wstring& json, const std::wstring& library) {
    if (library.find_first_of(L"\\/") == std::wstring::npos) return {};
    if ((library.size() > 2 && library[1] == L':') || library[0] == L'\\' || library[0] == L'/') return library;
    const size_t slash = json.find_last_of(L"\\/");
    return (slash == std::wstring::npos ? std::wstring{} : json.substr(0, slash + 1)) + library;
}
// The program as a player knows it, from where the runtime lies.
inline std::wstring RuntimeName(std::wstring json) {
    for (wchar_t& c : json) c = c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c + 32) : c;
    const auto has = [&](const wchar_t* word) { return json.find(word) != std::wstring::npos; };
    if (json.empty()) return {};
    if (has(L"virtualdesktop") || has(L"virtual desktop")) return L"Virtual Desktop";
    if (has(L"steamvr") || has(L"steamxr")) return L"SteamVR";
    if (has(L"oculus") || has(L"meta quest") || has(L"meta horizon")) return L"Meta Quest Link";
    if (has(L"mixedreality")) return L"Windows Mixed Reality";
    if (has(L"pimax")) return L"Pimax";
    if (has(L"varjo")) return L"Varjo";
    if (has(L"pico")) return L"PICO Connect";
    if (has(L"vive")) return L"VIVE";
    return L"A headset's program";
}

// What the headset itself said when it was asked (Headset.h). It is asked only when somebody presses for it or plays in VR: asking wakes its program.
enum class Answer { NotAsked, Asking, Silent, NoRuntime, NoHeadset, NoLoader, Found };
struct Seen {
    Answer answer = Answer::NotAsked;
    std::wstring name, software;     // "Meta Quest 3", "VirtualDesktopXR 1.0.10"
    int width = 0, height = 0;       // for each eye, as the runtime recommends
};

// --- The facts ------------------------------------------------------------------------------------------------------------------------------------

struct Port {
    int number = 0;
    std::wstring program;    // who has it; empty: Windows did not say
};
struct Facts {
    bool looked = false;         // the quick look is done
    bool scripted = false;       // and the setup script has answered
    // The release: what lies in our own folder.
    std::vector<std::wstring> missing;  // of its parts, by a name for people
    std::vector<std::wstring> servers;  // of the servers' programs
    bool loader = false;         // openxr_loader.dll beside the runner
    bool python = false, numpy = false, bots = false;
    // The game.
    bool chosen = false, gameThere = false;
    std::vector<Row> rows;
    // This PC now.
    bool ours = false;                  // a session of this launcher is on
    std::vector<std::wstring> others;   // servers or a game of somebody else's session
    std::vector<Port> ports;            // the ones the servers need that are taken
    std::wstring drive;
    uint64_t freeBytes = ~0ull;
    std::vector<std::wstring> overlays;
    // The headset.
    Runtime runtime;
    Answer answer = Answer::NotAsked;
    std::wstring headset;               // "Meta Quest 3"
    // What the player wants.
    int mode = 0, who = 0;
    uint64_t cardMemory = 0;            // the largest graphics card's own
};

inline std::wstring Join(const std::vector<std::wstring>& names, size_t most) {
    std::wstring out;
    for (size_t i = 0; i < names.size() && i < most; ++i) out += (i ? L", " : L"") + names[i];
    if (names.size() > most) out += L" and " + std::to_wstring(names.size() - most) + L" more";
    return out;
}

inline constexpr uint64_t kLittleSpace = 2ull << 30;

inline std::vector<Check> Checks(const Facts& f) {
    std::vector<Check> out;
    const auto add = [&](Id id, Degree degree, const wchar_t* name, std::wstring line, Mend mend = Mend::None) { out.push_back({id, degree, name, std::move(line), mend}); };
    const auto row = [&](const char* id) -> const Row* {
        for (const Row& r : f.rows) {
            if (r.id == id) return &r;
        }
        return nullptr;
    };
    const auto failed = [&](const char* id) {
        const Row* r = row(id);
        return r && !r->ok;
    };

    // Our own files.
    if (!f.missing.empty()) {
        add(Id::Release, Degree::Stop, L"Files", L"Missing: " + Join(f.missing, 3) + L". Unpack the whole download again; a virus scanner may have taken something.", Mend::Recheck);
    } else {
        add(Id::Release, Degree::Ready, L"Files", L"The runner and its scripts are there.");
    }
    if (!f.servers.empty()) {
        add(Id::Servers, Degree::Stop, L"Servers", L"Missing: " + Join(f.servers, 3) + L". Unpack the whole download again.", Mend::Recheck);
    } else {
        add(Id::Servers, Degree::Ready, L"Servers", f.ours ? L"Running, on this PC only." : L"On this PC only, while you play.");
    }

    // The game.
    if (!f.chosen) {
        add(Id::Game, Degree::Stop, L"Game", L"No folder chosen yet.", Mend::Browse);
    } else if (!f.gameThere || failed("game")) {
        add(Id::Game, Degree::Stop, L"Game", L"The folder you chose is not there any more, or has no game in it.", Mend::Browse);
    } else if (!f.scripted) {
        add(Id::Game, Degree::Wait, L"Game", L"Looking at its files.");
    } else if (failed("eboot_pin")) {
        add(Id::Build, Degree::Stop, L"Game", L"This is not the build it works with. Only build 56578, the last one for the PS4, does.", Mend::Browse);
    } else if (failed("param_sfo") || failed("packages") || failed("modules")) {
        add(Id::Game, Degree::Stop, L"Game", failed("packages") ? L"Some of its package files are missing or damaged." : L"This copy is not complete.", Mend::Browse);
    } else if (failed("packages_missing") || failed("modules_other") || failed("modules_unread") || failed("sku_config")) {
        add(Id::Game, Degree::Note, L"Game", L"Build 56578. A few of its files are missing or changed: some places may not load.", Mend::Folder);
    } else {
        add(Id::Game, Degree::Ready, L"Game", L"Build 56578.");
        if (failed("manifest") || failed("eboot_elf")) {
            add(Id::Prepared, Degree::Stop, L"Prepared", L"The servers need two lists out of your copy. They are made once, on this PC.", Mend::Prepare);
        } else {
            add(Id::Prepared, Degree::Ready, L"Prepared", L"The servers know your copy.");
        }
    }
    if (failed("network")) add(Id::Release, Degree::Stop, L"Runner", L"This runner has no private network of its own. Unpack the whole download again.", Mend::Recheck);

    // This PC now.
    if (!f.ours && !f.others.empty()) {
        add(Id::Session, Degree::Stop, L"Session", L"Another session is on: " + Join(f.others, 3) + L". End it first; this launcher does not touch it.", Mend::Recheck);
    } else if (!f.ours && !f.ports.empty()) {  // the start moves to free ones by itself
        std::vector<std::wstring> names;
        for (const Port& p : f.ports) names.push_back(std::to_wstring(p.number) + (p.program.empty() ? L"" : L" (" + p.program + L")"));
        add(Id::Ports, Degree::Note, L"Ports", L"In use: " + Join(names, 3) + L". The servers take others.");
    } else {
        add(Id::Ports, Degree::Ready, L"Ports", f.ours ? L"Yours." : L"Free.");
    }

    // The headset, for whoever plays in one.
    if (f.mode != settings::kMonitor) {
        if (!f.loader) {
            add(Id::Runtime, Degree::Stop, L"OpenXR", L"openxr_loader.dll is missing beside the runner.", Mend::Recheck);
        } else if (f.runtime.json.empty()) {
            add(Id::Runtime, Degree::Stop, L"OpenXR", L"No headset's program is set as this PC's OpenXR runtime. You set it in that program.", Mend::Recheck);
        } else if (!f.runtime.Whole()) {
            add(Id::Runtime, Degree::Stop, L"OpenXR", f.runtime.name + L" is set, but its files are gone. Set another in that program's own settings.", Mend::Recheck);
        } else {
            add(Id::Runtime, Degree::Ready, L"OpenXR", f.runtime.name + L".");
        }
        if (out.back().degree == Degree::Ready) {
            switch (f.answer) {
                case Answer::NotAsked: add(Id::Headset, Degree::Wait, L"Headset", f.ours ? L"The game has it now." : L"Asked when you press Play. Connect it first.", f.ours ? Mend::None : Mend::Ask); break;
                case Answer::Asking: add(Id::Headset, Degree::Wait, L"Headset", L"Asking its program."); break;
                case Answer::Silent: add(Id::Headset, Degree::Note, L"Headset", f.runtime.name + L" did not answer. Start it, then ask again.", Mend::Ask); break;
                case Answer::NoRuntime: add(Id::Headset, Degree::Note, L"Headset", f.runtime.name + L" does not run. Start it, then ask again.", Mend::Ask); break;
                case Answer::NoHeadset: add(Id::Headset, Degree::Note, L"Headset", L"None is connected. Connect it, then ask again.", Mend::Ask); break;
                case Answer::NoLoader: add(Id::Headset, Degree::Note, L"Headset", L"It could not be asked from here. The game asks it itself."); break;
                case Answer::Found: add(Id::Headset, Degree::Ready, L"Headset", f.headset.empty() ? L"Connected." : f.headset + L"."); break;
            }
        }
    }

    // The AI players. Without them the game still starts.
    if (f.who != settings::kNobody) {
        if (!f.bots) {
            add(Id::Players, Degree::Note, L"AI players", L"Their files are missing, so nobody comes. The game starts without them.", Mend::Recheck);
        } else if (!f.python || !f.numpy) {
            add(Id::Players, Degree::Note, L"AI players", f.python ? L"A part they need (numpy) is missing, so nobody comes. The game starts without them." : L"The Python they run with is missing, so nobody comes. The game starts without them.", Mend::Recheck);
        } else {
            add(Id::Players, Degree::Ready, L"AI players", L"Ready. They are on this PC only.");
        }
    }

    if (f.freeBytes < kLittleSpace) {
        add(Id::Disk, Degree::Note, L"Space", L"Only " + std::to_wstring(f.freeBytes >> 20) + L" MB are free on " + f.drive + L" Sessions keep their logs there.", Mend::Folder);
    }
    if (!f.overlays.empty()) add(Id::Overlays, Degree::Note, L"Overlays", Join(f.overlays, 3) + L" draws over games. If the game closes at the start, close that first.");
    return out;
}

inline std::vector<Check> WorstFirst(std::vector<Check> checks) {
    std::stable_sort(checks.begin(), checks.end(), [](const Check& a, const Check& b) { return a.degree > b.degree; });
    return checks;
}
inline const Check* FirstStop(const std::vector<Check>& checks) {
    for (const Check& c : checks) {
        if (c.degree == Degree::Stop) return &c;
    }
    return nullptr;
}

inline ui::Level Lamp(Degree d) {
    static constexpr ui::Level kLevels[] = {ui::Level::Good, ui::Level::Wait, ui::Level::Note, ui::Level::Bad};
    return kLevels[static_cast<int>(d)];
}

// --- Home's big button ------------------------------------------------------------------------------------------------------------------------------

// `preparing`: how far that is, below 0 when there is no telling; nothing: it does not run. `press`: what the buttons do.
struct Doing {
    const wchar_t* preparing = nullptr;
    float part = -1;
};
template <class Press>
ui::Stand StandFrom(const Facts& f, const Doing& doing, Press press) {
    ui::Stand s;
    const std::vector<Check> checks = Checks(f);
    if (f.looked) {
        for (const Check& c : checks) {
            // Home has the four a player thinks of; the others only when something is wrong with them. The System page has them all.
            const bool always = c.id == Id::Game || c.id == Id::Build || c.id == Id::Servers || c.id == Id::Headset || c.id == Id::Players;
            if (c.id == Id::Disk || c.id == Id::Overlays || (!always && c.degree == Degree::Ready)) continue;
            ui::Finding found{Lamp(c.degree), c.name, c.line, {}, {}, c.degree == Degree::Stop};
            if (c.mend != Mend::None) found.fix = Word(c.mend), found.mend = [press, m = c.mend] { press(m); };
            s.findings.push_back(std::move(found));
        }
    }
    const auto big = [&](Mend m) { s.big = {Word(m), [press, m] { press(m); }}; };
    const Check* stop = FirstStop(checks);
    s.big.word = L"Play";
    if (f.ours) {
        s.stage = ui::Stage::GameRunning, s.line = L"The game is running. You can close this window.";
    } else if (doing.preparing) {
        s.stage = ui::Stage::Preparing, s.line = doing.preparing, s.part = doing.part, s.big.word = Word(Mend::Prepare);
    } else if (!f.looked) {
        s.stage = ui::Stage::Looking, s.line = L"Looking.";
    } else if (stop && stop->id == Id::Game && !f.chosen) {
        s.stage = ui::Stage::NoGame, s.line = L"Choose the folder your game is in.", big(Mend::Browse);
    } else if (stop && stop->id == Id::Prepared) {
        s.stage = ui::Stage::NotPrepared, s.line = L"Your game is read once, so that the servers know it. That can take some minutes. Nothing in its folder is changed.", big(Mend::Prepare);
    } else if (stop) {
        s.stage = ui::Stage::Wrong, s.line = stop->line, big(stop->mend == Mend::None ? Mend::Recheck : stop->mend);
    } else if (!f.scripted) {
        s.stage = ui::Stage::Looking, s.line = L"Looking at your game.";
    } else {
        s.stage = ui::Stage::Ready;
        s.line = f.mode == settings::kMonitor ? L"Ready." : L"Ready. Connect your headset, then press Play.";
    }
    return s;
}

}  // namespace app::checks
