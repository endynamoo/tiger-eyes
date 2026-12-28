// SPDX-License-Identifier: GPL-2.0-or-later
// The player's choices (src/Settings.h): every value of every one goes into launcher.ini and comes back, a choice that is so anyway leaves no line, a
// line that says nothing sensible does not count, and what else is in the file stays. Run: build\bin\settings_selftest.exe
#include <set>

#include "Settings.h"
#include "check.h"

using namespace app;
using settings::Id;
using settings::Kind;

int main() {
    const std::string mine = "; my own words\r\ngame_dir=X:\\Games\\D1\r\nD1_PRESENT_PACE=2\r\n";
    std::set<std::string> keys;
    bool comesBack = true, noLine = true, keeps = true, named = true, defaults = true;
    int values = 0;
    for (const settings::Setting& s : settings::kSettings) {
        named = named && s.name && *s.name && keys.insert(s.key).second && &settings::Of(s.id) == &s;
        const int least = s.kind == Kind::Number ? s.least : 0, most = s.kind == Kind::Number ? s.most : s.kind == Kind::Switch ? 1 : settings::Words(s) - 1;
        named = named && s.normal >= least && s.normal <= most && (s.kind == Kind::Number || s.kind == Kind::Switch || settings::Words(s) >= 2);
        if (s.kind == Kind::Number) named = named && s.step > 0 && (s.normal - s.least) % s.step == 0 && (s.most - s.least) % s.step == 0;
        for (int v = least; v <= most; v += s.kind == Kind::Number ? s.step : 1) {
            const std::string text = settings::Choose(mine, s, v);
            ++values;
            if (s.waits) {  // shown, and nothing more
                noLine = noLine && text == mine && settings::Now(ini::Set(mine, s.key, s.values[0] ? s.values[v] : "on"), s) == s.normal;
                continue;
            }
            comesBack = comesBack && settings::Now(text, s) == v;
            keeps = keeps && text.starts_with(mine);
            if (v == s.normal) noLine = noLine && text == mine;
            defaults = defaults && settings::Defaults(text, s.page) == mine;
        }
        for (const char* nonsense : {"", "?", "99999", "-1", "ON"}) comesBack = comesBack && settings::Now(ini::Set("", s.key, nonsense), s) == s.normal;
    }
    std::printf("      %d values of %d settings\n", values, static_cast<int>(std::size(settings::kSettings)));
    Check(named, "each has a name, a key of its own and a default it can have");
    Check(comesBack, "every value comes back out of launcher.ini, and nonsense counts as the default");
    Check(noLine, "what is so anyway leaves no line");
    Check(keeps, "other lines of the file stay as they are");
    Check(defaults, "Default on a page takes its lines out, and only those");

    // The file itself (kit/Ini.h).
    Is(ini::Set("a=1\nb=2\na=3\n", "A", "4"), "A=4\nb=2\n", "a key once, whatever its case, with the file's own line ends");
    Is(ini::Get("\xEF\xBB\xBF; x\n[s]\n k = v w \n", "k").value_or("none"), "v w", "a mark at the start, comments, sections and blanks");
    Check(ini::GetInt("n=12x\n", "n", 7) == 7 && ini::GetInt("n=-3\n", "n", 7) == -3, "whole numbers only");

    // The interface's size goes with the picture's shape, as in the runner.
    const std::string eye = "vr.eye=on\n";
    Check(settings::Now("", Id::HudSize) == 100 && settings::Now(eye, Id::HudSize) == 70 && settings::Now(eye + "vr.hudsize=100\n", Id::HudSize) == 100, "the interface: as the game has it, and 70 % in an eye's shape");
    Check(settings::Choose(eye, Id::HudSize, 70) == eye && settings::Choose(eye, Id::HudSize, 100) == eye + "vr.hudsize=100\n" && settings::Choose("", Id::HudSize, 70) == "vr.hudsize=70\r\n", "each time only what differs is kept");

    // The resolution that chooses itself.
    Is(settings::Size("", 24ull << 30), "1920x1080", "on the monitor 1080p, whatever the card");
    Is(settings::Size("play.mode=stereo\n", 16ull << 30), "3840x2160", "in a headset 4K, with a card that has room for it");
    Is(settings::Size("play.mode=cinema\n", 8ull << 30), "1920x1080", "and not with a smaller one");
    Is(settings::Size("play.mode=stereo\ngraphics.size=2560x1440\n", 16ull << 30), "2560x1440", "what somebody picks counts");

    // Nothing here can say another server.
    bool here = true;
    for (const settings::Setting& s : settings::kSettings) here = here && std::string(s.key).find("server") == std::string::npos && std::string(s.key).find("relay") == std::string::npos;
    Check(here, "no setting chooses a server");
    return Done();
}
