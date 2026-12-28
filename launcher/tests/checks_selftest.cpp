// SPDX-License-Identifier: GPL-2.0-or-later
// The checks before a start (src/Checks.h): what stops one, what is only worth knowing, the button beside each, what Home's big button says, and that the
// player reads nothing about where a game comes from. Run: build\bin\checks_selftest.exe
#include <algorithm>

#include "Checks.h"
#include "check.h"
#include "kit/SystemInfo.h"

using namespace app;
using checks::Degree;
using checks::Id;
using checks::Mend;

namespace {

checks::Facts Good() {
    checks::Facts f;
    f.looked = f.scripted = f.loader = f.python = f.numpy = f.bots = f.chosen = f.gameThere = true;
    for (const char* id : {"pwsh", "game", "eboot_pin", "param_sfo", "packages", "modules", "manifest", "eboot_elf", "emulator", "servers"}) f.rows.push_back({id, true, "detail"});
    f.runtime = {L"C:\\x\\virtualdesktop.json", true, true, L"Virtual Desktop"};
    f.drive = L"C:";
    return f;
}
checks::Facts Without(const char* row) {
    checks::Facts f = Good();
    f.rows.push_back({row, false, "Dump your own copy"});
    std::erase_if(f.rows, [row](const checks::Row& r) { return r.id == row && r.ok; });
    return f;
}
const checks::Check* Find(const std::vector<checks::Check>& all, Id id) {
    for (const checks::Check& c : all) {
        if (c.id == id) return &c;
    }
    return nullptr;
}
bool Stops(const checks::Facts& f, Id id, Mend mend) {
    const std::vector<checks::Check> all = checks::Checks(f);
    const checks::Check* c = checks::FirstStop(all);
    return c && c->id == id && c->mend == mend;
}
bool Notes(const checks::Facts& f, Id id) {
    const std::vector<checks::Check> all = checks::Checks(f);
    const checks::Check* c = Find(all, id);
    return c && c->degree == Degree::Note && !checks::FirstStop(all);
}
ui::Stand Stand(const checks::Facts& f, const checks::Doing& doing = {}, Mend* pressed = nullptr) {
    return checks::StandFrom(f, doing, [pressed](Mend m) {
        if (pressed) *pressed = m;
    });
}

}  // namespace

int main() {
    const std::vector<checks::Check> good = checks::Checks(Good());
    Check(!checks::FirstStop(good) && std::all_of(good.begin(), good.end(), [](const checks::Check& c) { return c.degree == Degree::Ready; }), "all is well: nothing to do");
    Check(!Find(good, Id::Headset) && !Find(good, Id::Players), "a headset and AI players are looked at only if somebody wants them");

    // --- What stops a start, and its button
    checks::Facts f = Good();
    f.chosen = f.gameThere = false;
    Check(Stops(f, Id::Game, Mend::Browse), "no folder chosen");
    f.chosen = true;
    Check(Stops(f, Id::Game, Mend::Browse), "the folder is gone");
    Check(Stops(Without("eboot_pin"), Id::Build, Mend::Browse), "another build");
    Check(Stops(Without("packages"), Id::Game, Mend::Browse) && Stops(Without("modules"), Id::Game, Mend::Browse) && Stops(Without("param_sfo"), Id::Game, Mend::Browse), "a copy that is not whole");
    Check(Stops(Without("manifest"), Id::Prepared, Mend::Prepare) && Stops(Without("eboot_elf"), Id::Prepared, Mend::Prepare), "not prepared yet");
    Check(Stops(Without("network"), Id::Release, Mend::Recheck), "a runner without a network of its own");
    f = Good(), f.missing = {L"the runner"};
    Check(Stops(f, Id::Release, Mend::Recheck), "the runner is missing");
    f = Good(), f.servers = {L"d1-responder"};
    Check(Stops(f, Id::Servers, Mend::Recheck), "a server is missing");
    f = Good(), f.others = {L"d1-responder.exe"};
    Check(Stops(f, Id::Session, Mend::Recheck), "somebody else's session is on");
    f.ours = true;
    Check(!checks::FirstStop(checks::Checks(f)), "our own is none of that");
    f = Good(), f.mode = settings::kStereo, f.loader = false;
    Check(Stops(f, Id::Runtime, Mend::Recheck), "VR without the loader");
    f = Good(), f.mode = settings::kCinema, f.runtime = {};
    Check(Stops(f, Id::Runtime, Mend::Recheck), "VR without a headset's program");
    f.runtime = {L"x", true, false, L"SteamVR"};
    Check(Stops(f, Id::Runtime, Mend::Recheck), "one that is not there any more");
    f.mode = settings::kMonitor;
    Check(!checks::FirstStop(checks::Checks(f)), "and on the monitor nobody minds");

    // --- What is only worth knowing
    Check(Notes(Without("packages_missing"), Id::Game) && Notes(Without("modules_unread"), Id::Game) && Notes(Without("sku_config"), Id::Game), "small faults of the copy");
    f = Good(), f.ports = {{80, L""}, {8080, L"other.exe"}};
    Check(Notes(f, Id::Ports), "a taken port: the servers take another");
    f = Good(), f.who = settings::kFriends, f.numpy = false;
    Check(Notes(f, Id::Players), "AI players without their Python: the game starts without them");
    f = Good(), f.freeBytes = 100u << 20;
    Check(Notes(f, Id::Disk), "little space");
    f = Good(), f.mode = settings::kStereo;
    for (const checks::Answer a : {checks::Answer::Silent, checks::Answer::NoRuntime, checks::Answer::NoHeadset}) {
        f.answer = a;
        Check(Notes(f, Id::Headset), "a headset that is not there yet is no fault before Play");
    }

    // --- Home's button
    Mend pressed = Mend::None;
    ui::Stand s = Stand(Good());
    Check(s.stage == ui::Stage::Ready && s.big.word == L"Play" && !s.big.press && s.line == L"Ready.", "Play");
    f = {};
    Check(Stand(f).stage == ui::Stage::Looking && Stand(f).findings.empty(), "before the first look");
    f = Good(), f.scripted = false, f.rows.clear();
    Check(Stand(f).stage == ui::Stage::Looking, "while the game's files are looked at");
    f = Good(), f.chosen = f.gameThere = f.scripted = false, f.rows.clear();
    s = Stand(f, {}, &pressed), s.big.press();
    Check(s.stage == ui::Stage::NoGame && s.big.word == L"Browse" && pressed == Mend::Browse, "Browse");
    s = Stand(Without("manifest"), {}, &pressed), s.big.press();
    Check(s.stage == ui::Stage::NotPrepared && s.big.word == L"Prepare" && pressed == Mend::Prepare, "Prepare");
    s = Stand(Without("manifest"), {L"Reading.", 0.5f});
    Check(s.stage == ui::Stage::Preparing && !s.big.press && s.part == 0.5f, "while it does that");
    s = Stand(Without("eboot_pin"), {}, &pressed), s.big.press();
    Check(s.stage == ui::Stage::Wrong && s.big.word == L"Browse" && pressed == Mend::Browse && !s.line.empty(), "what is wrong, and the button that mends it is the big one");
    f = Good(), f.ours = true;
    Check(Stand(f).stage == ui::Stage::GameRunning && !Stand(f).big.press, "while a session is on");
    f = Good(), f.overlays = {L"RTSS"}, f.freeBytes = 1;
    Check(Stand(f).findings.size() == Stand(Good()).findings.size(), "Home shows what a start needs, the System page the rest");

    // --- Not a word about where a game comes from, or what the scripts say about it
    bool quiet = true, buttons = true;
    for (const char* row : {"game", "eboot_pin", "param_sfo", "packages", "packages_missing", "modules", "modules_other", "modules_unread", "sku_config", "manifest", "eboot_elf", "network"}) {
        for (const checks::Check& c : checks::Checks(Without(row))) {
            std::wstring low = c.line;
            for (wchar_t& ch : low) ch = static_cast<wchar_t>(towlower(ch));
            for (const wchar_t* word : {L"dump", L"decrypt", L"download it", L"piracy", L"jailbreak", L"http", L"cusa", L"pkg"}) quiet = quiet && low.find(word) == std::wstring::npos;
            if (c.degree == Degree::Stop) buttons = buttons && c.mend != Mend::None;
        }
    }
    Check(quiet, "the player reads: choose a folder, and nothing else about the game's files");
    Check(buttons, "every stop has a button");

    // --- The setup script's answer
    const std::vector<checks::Row> rows = checks::ReadRows("\xEF\xBB\xBF{\"servers\":\"local\"}\r\nsome warning\n{\"check\":\"game\",\"ok\":true,\"detail\":\"X:\\\\g\",\"fix\":\"\"}\n{\"check\":\"manifest\",\"ok\":false,\"detail\":\"missing\"}\n{\"check\":");
    Check(rows.size() == 2 && rows[0].ok && rows[0].detail == "X:\\g" && rows[1].id == "manifest" && !rows[1].ok, "its lines, and nothing that is not one");

    // --- The runtime's json
    Check(checks::LibraryPath(L"{\"runtime\": {\"library_path\": \"..\\\\bin\\/x.dll\"}}") == L"..\\bin/x.dll" && checks::LibraryPath(L"{}").empty(), "the library a runtime names");
    Check(checks::LibraryFile(L"C:\\a\\r.json", L".\\x.dll") == L"C:\\a\\.\\x.dll" && checks::LibraryFile(L"C:\\a\\r.json", L"x.dll").empty() && checks::LibraryFile(L"C:\\a\\r.json", L"D:\\x.dll") == L"D:\\x.dll", "and where it is");
    Check(checks::RuntimeName(L"C:\\Program Files\\Virtual Desktop Streamer\\OpenXR\\virtualdesktop-openxr.json") == L"Virtual Desktop" && checks::RuntimeName(L"").empty(), "a name for people");
    Check(sysinfo::Overlays({L"RTSS.exe", L"game.exe"}).size() == 1, "programs that draw over games");
    return Done();
}
