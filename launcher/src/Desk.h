// SPDX-License-Identifier: GPL-2.0-or-later
// What all pages share: the player's choices, the facts of the last look, the session, and what the buttons do. One of each, so two pages cannot show
// two values. The disk, Windows and everything slow come in as functions (Ways; Pages.cpp has the real ones), so tests/pages_selftest.cpp presses
// every button without them.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Checks.h"
#include "People.h"
#include "RunLog.h"
#include "Settings.h"
#include "kit/Page.h"

namespace app {

struct Ways {
    std::function<std::string()> readIni;
    // launcher.ini read anew, changed and written whole.
    std::function<bool(const std::function<std::string(std::string)>&)> changeIni;
    std::function<void(const std::string& ini, checks::Facts*)> quick;       // at once
    std::function<bool(const std::string& ini, checks::Facts*)> script;      // some seconds
    std::function<bool(const std::string& ini)> prepare;                     // minutes
    std::function<checks::Seen(const std::string& ini)> headset;             // up to half a minute
    std::function<runlog::State()> session;                                  // quick
    std::function<bool()> begin, stop;
    std::function<std::wstring(const std::wstring&)> gameIn;                 // the game's folder in what was picked; empty: there is none
    std::function<bool(const std::string& ini, std::vector<people::Person>*)> friends;                 // some seconds
    std::function<bool(const std::string& ini, const std::vector<std::string>& names)> crew;           // the same
    std::function<std::vector<std::wstring>()> backups;                      // of the Guardian, oldest first
    std::function<bool(const std::string& ini, const std::wstring& name)> putBack;
    std::function<bool(const std::string& ini)> startOver;
};

class Desk {
public:
    Desk(ui::Host& host, Ways ways) : host_(host), ways_(std::move(ways)) {}

    std::string ini;
    checks::Facts facts;
    runlog::State last;                       // the session that is on, or the last one
    checks::Seen seen;                        // the headset, once asked
    std::vector<people::Person> friends;
    std::wstring friendsWhy;                  // why there are none to show
    bool asking = false;                      // for the friends
    ui::Host& host() { return host_; }
    const Ways& ways() const { return ways_; }

    // --- The choices
    void Read() {
        if (host_.Picture() || !ways_.readIni) return;
        ini = ways_.readIni();
        facts.mode = settings::Now(ini, settings::Id::Mode), facts.who = settings::Now(ini, settings::Id::Who);
    }
    int Now(settings::Id id) const { return settings::Now(ini, id); }
    bool Change(const std::function<std::string(std::string)>& f) {
        bool ok = true;
        if (host_.Picture() || !ways_.changeIni) {
            ini = f(ini);
        } else if (!(ok = ways_.changeIni(f))) {
            host_.Say(L"This could not be saved. The launcher's folder does not take a file just now.");
        }
        Read();  // what is shown is what is so
        return ok;
    }
    bool Choose(settings::Id id, int value) {
        return Change([&](std::string text) { return settings::Choose(text, id, value); });
    }

    // What the resolution that chooses itself comes to.
    std::wstring SizeLine() const {
        const bool vr = settings::InHeadset(ini), large = facts.cardMemory >= settings::kRoomFor4K;
        return !vr ? L"1080p on the monitor. In a headset 4K, if your card has room for it." : large ? L"4K now: it looks much better in a headset, and your card has room for it." : L"1080p now: your graphics card has less memory than 4K in a headset wants.";
    }

    // --- The look. `again`: the setup script is asked too, though the game has not changed.
    void Look(bool again = false) {
        if (host_.Picture() || !ways_.quick) return;
        Read();
        if (ways_.session) last = ways_.session();
        const checks::Answer answer = facts.answer;
        ways_.quick(ini, &facts);
        facts.ours = last.on, facts.answer = last.on ? checks::Answer::NotAsked : answer, facts.headset = seen.name;
        if (looking_ || preparing_ || last.on || !ways_.script) return;
        if (facts.scripted && !again) return;
        if (!facts.gameThere || !facts.missing.empty()) return;
        looking_ = true, scriptWhy_ = false;
        if (again) facts.scripted = false;
        auto found = std::make_shared<checks::Facts>(facts);
        auto ok = std::make_shared<bool>(false);
        host_.Work([found, ok, text = ini, script = ways_.script] { *ok = script(text, found.get()); },
                   [this, found, ok] {
                       looking_ = false;
                       if (*ok) facts.rows = found->rows, facts.scripted = true;
                       scriptWhy_ = !*ok;
                       host_.Redraw();
                   });
    }
    bool Looking() const { return looking_; }

    ui::Stand Stand() {
        const checks::Doing doing{preparing_ ? L"Reading your game. You can leave this window open and do something else." : nullptr, -1};
        checks::Facts now = facts;
        now.ours = last.on;
        ui::Stand s = checks::StandFrom(now, doing, [this](checks::Mend m) { Do(m); });
        if (scriptWhy_ && s.stage == ui::Stage::Looking) {
            s.stage = ui::Stage::Wrong, s.line = L"Your game could not be looked at. The launcher's log says why.", s.big = {L"Recheck", [this] { Look(true); }};
        }
        if (last.on && !last.running) s.line = last.step.empty() ? L"Starting." : last.step;
        if (last.on) s.second = {L"Stop", [this] { AskToStop(); }};
        if (last.any && last.bad && !last.reported && !last.on && s.SetUp()) {
            s.findings.push_back({ui::Level::Note, L"Last session", last.says, L"Report", [this] { host_.Go(L"Report"); }, false});
        }
        return s;
    }
    bool Starting() const { return last.on && !last.running; }

    // --- The buttons
    void Do(checks::Mend m) {
        switch (m) {
            case checks::Mend::Recheck: Look(true); break;
            case checks::Mend::Browse: Browse(); break;
            case checks::Mend::Prepare: Prepare(); break;
            case checks::Mend::Folder: host_.Open(host_.Where().game); break;
            case checks::Mend::Ask: AskHeadset(); break;
            default: break;
        }
    }
    void Browse() {
        const std::wstring picked = host_.PickFolder(L"Choose the folder your game is in");
        if (picked.empty()) return;
        const std::wstring game = ways_.gameIn ? ways_.gameIn(picked) : picked;
        if (game.empty()) {
            host_.Say(L"There is no game in that folder.");
            return;
        }
        Change([&](std::string text) { return ini::Set(text, "game_dir", Utf8(game)); });
        host_.FindAgain();
        Look();
    }
    void Prepare() {
        if (preparing_ || last.on || host_.Picture() || !ways_.prepare) return;
        preparing_ = true;
        host_.KeepOpen(L"Your game is being read. Leave this window open until that is done.");
        auto ok = std::make_shared<bool>(false);
        host_.Work([ok, text = ini, prepare = ways_.prepare] { *ok = prepare(text); },
                   [this, ok] {
                       preparing_ = false;
                       host_.KeepOpen({});
                       host_.Say(*ok ? L"Done: the servers know your game." : L"That did not work. The launcher's log says why.");
                       Look(true);
                       host_.Redraw();
                   });
    }
    void AskHeadset() {
        if (facts.answer == checks::Answer::Asking || last.on || host_.Picture() || !ways_.headset) return;
        facts.answer = checks::Answer::Asking;
        auto got = std::make_shared<checks::Seen>();
        host_.Work([got, text = ini, ask = ways_.headset] { *got = ask(text); },
                   [this, got] {
                       seen = *got, facts.answer = seen.answer, facts.headset = seen.name;
                       host_.Redraw();
                   });
    }
    // Empty: it starts. Else why not.
    std::wstring Play() {
        if (host_.Picture() || last.on || !ways_.begin) return {};
        if (!ways_.begin()) return L"Windows did not let the session start. The launcher's log says more.";
        last = ways_.session();
        return {};
    }
    void AskToStop() {
        host_.Ask({L"End the session?", L"The game is closed at once. Leaving it through its own menu first is the gentler way.", L"End",
                   L"Back", [this] {
                       if (ways_.stop && !ways_.stop()) host_.Say(L"There is no session to end.");
                   }, {}});
    }

    void AskFriends() {
        if (asking || host_.Picture() || !ways_.friends) return;
        if (!facts.bots || !facts.python) {
            friendsWhy = L"The AI players' files or the Python they run with are missing.";
            return;
        }
        asking = true;
        auto got = std::make_shared<std::vector<people::Person>>();
        auto ok = std::make_shared<bool>(false);
        host_.Work([got, ok, text = ini, ask = ways_.friends] { *ok = ask(text, got.get()); },
                   [this, got, ok] {
                       asking = false;
                       friendsWhy = *ok ? L"" : L"Their list could not be read. The launcher's log says why.";
                       if (*ok) friends = *got;
                       host_.Redraw();
                   });
    }
    // In or out of the crew: who comes along wherever you go.
    void SetCrew(size_t i, bool in) {
        if (i >= friends.size() || asking) return;
        std::vector<std::string> names;
        for (size_t k = 0; k < friends.size(); ++k) {
            if (k == i ? in : friends[k].crew) names.push_back(friends[k].name);
        }
        if (static_cast<int>(names.size()) > people::kCrewMost) {
            host_.Say(L"No more than five can come along. Take somebody out first.");
            return;
        }
        friends[i].crew = in;
        if (host_.Picture() || !ways_.crew) return;
        asking = true;
        auto ok = std::make_shared<bool>(false);
        host_.Work([ok, names, text = ini, crew = ways_.crew] { *ok = crew(text, names); },
                   [this, ok] {
                       asking = false;
                       if (!*ok) host_.Say(L"Your crew could not be changed.");
                       AskFriends();
                   });
    }

    // About ten times a second, whichever page is in view. True: draw again.
    bool Tick() {
        if (host_.Picture()) return false;
        bool again = Starting() || preparing_ || looking_ || asking || facts.answer == checks::Answer::Asking;
        if (++ticks_ % 5 == 0 && ways_.session && (last.on || ticks_ % 20 == 0)) {
            const runlog::State now = ways_.session();
            const bool changed = now.on != last.on || now.running != last.running || now.step != last.step || now.name != last.name || now.reported != last.reported;
            const bool over = last.on && !now.on;
            last = now;
            if (over) Look();
            again = again || changed;
        }
        return again;
    }

    static std::string Utf8(const std::wstring& text) {  // without Windows: a path may hold any letter
        std::string out;
        for (size_t i = 0; i < text.size(); ++i) {
            uint32_t c = static_cast<uint16_t>(text[i]);
            if (c >= 0xD800 && c < 0xDC00 && i + 1 < text.size()) c = 0x10000 + ((c - 0xD800) << 10) + (static_cast<uint16_t>(text[++i]) - 0xDC00);
            if (c < 0x80) out += static_cast<char>(c);
            else if (c < 0x800) out += static_cast<char>(0xC0 | c >> 6), out += static_cast<char>(0x80 | (c & 63));
            else if (c < 0x10000) out += static_cast<char>(0xE0 | c >> 12), out += static_cast<char>(0x80 | (c >> 6 & 63)), out += static_cast<char>(0x80 | (c & 63));
            else out += static_cast<char>(0xF0 | c >> 18), out += static_cast<char>(0x80 | (c >> 12 & 63)), out += static_cast<char>(0x80 | (c >> 6 & 63)), out += static_cast<char>(0x80 | (c & 63));
        }
        return out;
    }

private:
    ui::Host& host_;
    Ways ways_;
    bool looking_ = false, preparing_ = false, scriptWhy_ = false;
    int ticks_ = 0;
};

}  // namespace app
