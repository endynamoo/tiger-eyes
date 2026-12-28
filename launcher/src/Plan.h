// SPDX-License-Identifier: GPL-2.0-or-later
// What one start does, in words and before anything runs: the settings file, the profile, the environment and the command lines. It is what
// tools/ps4_setup/d1-native-run.py does for a developer; tests/test_own_launcher.py holds the two against each other, text for text. The start
// itself stays the release's own (tools/launcher/Start-D1Session.ps1). No Windows code: tests/plan_selftest.cpp.
//
// The servers are always the ones on this PC. That is no setting: Settings() writes it, Allowed() refuses anything that would say otherwise, and
// Check() looks at the finished plan once more.
#pragma once

#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Settings.h"

namespace app::plan {

using Pairs = std::vector<std::pair<std::string, std::string>>;  // in order; a name once

inline void Put(Pairs* pairs, const std::string& name, const std::string& value) {
    for (auto& [k, v] : *pairs) {
        if (k == name) {
            v = value;
            return;
        }
    }
    pairs->emplace_back(name, value);
}
inline std::string Get(const Pairs& pairs, const std::string& name) {
    for (const auto& [k, v] : pairs) {
        if (k == name) return v;
    }
    return {};
}

// A setting of the game that may be handed on: D1_ and capitals, and nothing that chooses a server or lets something be sent.
inline bool Allowed(std::string_view name) {
    if (name.size() < 4 || name.substr(0, 3) != "D1_") return false;
    for (const char c : name) {
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) return false;
    }
    for (const std::string_view no : {"D1_SERVERS", "D1_RELAY_URL", "D1_LOCAL_RELAY_URL", "D1_LAUNCHER_RELAY_URL", "D1_TEST_RELAY_URL", "D1_SHADNET_SERVER", "D1_WEBAPI_SERVER",
                                      "D1_MODS_SERVER", "D1_PLAYTRACE", "D1_NET_CONTAINED", "D1_NET_REDIRECT"}) {
        if (name == no) return false;
    }
    return name.find("RELAY") == std::string_view::npos;
}

// Where things lie. Each folder without a slash at its end.
struct Folders {
    std::string root;      // of the release: tools\, ps4\, bin\, lab\ are in it
    std::string game;      // what the player chose
    std::string servers;   // empty: the release's own bin\servers
    std::string python;    // the program; empty: the release's own bin\python\python.exe
    std::string bots;      // lab\crucible-bots; empty: the release's own
    std::string work;      // another place for the game's working files and saves (tests); empty: the usual one
    std::string Servers() const { return servers.empty() ? root + "\\bin\\servers" : servers; }
    std::string Python() const { return python.empty() ? root + "\\bin\\python\\python.exe" : python; }
    std::string Bots() const { return bots.empty() ? root + "\\lab\\crucible-bots" : bots; }
    std::string Shell() const { return root + "\\bin\\pwsh\\pwsh.exe"; }
    std::string Script() const { return root + "\\tools\\launcher\\Start-D1Session.ps1"; }
    std::string Native() const { return root + "\\bin\\native"; }
    std::string Log() const { return Native() + "\\user\\log\\shad_log.txt"; }
};

inline std::string Hundredth(int n) {  // 75 -> "0.75"
    char text[32];
    std::snprintf(text, sizeof(text), "%d.%02d", n / 100, n % 100);
    return text;
}

// The settings file's lines: what d1-native-run.py's settings_text writes, and over it what the player chose. Only what differs from the
// game's own default is said, so that what somebody sets in the game (F10) stays. `more`: launcher.ini's own D1_ lines, for whoever knows them.
// `cardMemory`: the graphics card's own, for the resolution that chooses itself.
inline Pairs Settings(std::string_view ini, const Pairs& more = {}, unsigned long long cardMemory = 0) {
    using settings::Id;
    const int mode = settings::Now(ini, Id::Mode);
    const std::string size = settings::Size(ini, cardMemory);
    const size_t x = size.find('x');
    Pairs out = {{"D1_SERVERS", "local"}, {"D1_LAUNCHER_WIDTH", size.substr(0, x)}, {"D1_LAUNCHER_HEIGHT", size.substr(x + 1)}};
    const auto changed = [&](Id id) { return settings::Now(ini, id) != settings::Normal(ini, settings::Of(id)); };
    const auto say = [&](Id id, const char* name, const std::string& value) {
        if (changed(id)) Put(&out, name, value);
    };
    const auto number = [&](Id id) { return settings::Now(ini, id); };
    const bool atOnce = settings::Now(ini, Id::Eyes) == 0;  // both eyes out of one frame
    if (mode != settings::kMonitor) Put(&out, "D1_VR", mode == settings::kCinema ? "1" : atOnce ? "3" : "2");
    if (mode == settings::kStereo) {
        Put(&out, "D1_FPS", "0");  // the headset sets the pace: two pictures for each of its own
    } else {
        say(Id::Rate, "D1_FPS", settings::Value(ini, Id::Rate));
    }
    if (mode != settings::kMonitor) {
        say(Id::ScreenWidth, "D1_VR_SCREEN_WIDTH", Hundredth(number(Id::ScreenWidth)));
        say(Id::ScreenDistance, "D1_VR_SCREEN_DISTANCE", Hundredth(number(Id::ScreenDistance)));
        say(Id::Vibration, "D1_VR_RUMBLE", Hundredth(number(Id::Vibration)));
        say(Id::Hand, "D1_VR_HAND", settings::Value(ini, Id::Hand));
        say(Id::Pads, "D1_VR_INPUT", "0");
    }
    if (mode == settings::kStereo) {
        if (number(Id::Turning)) Put(&out, "D1_VR_SNAP", settings::Value(ini, Id::Snap));
        else say(Id::Turn, "D1_VR_TURN", std::to_string(number(Id::Turn)));
        say(Id::GunAim, "D1_VR_AIM", settings::Value(ini, Id::GunAim));
        say(Id::Dot, "D1_VR_DOT", "0");
        say(Id::AimHelp, "D1_VR_AIM_HELP", "0");
        say(Id::Muzzle, "D1_VR_SHOT", "gun");
        if (!settings::IsOn(ini, Id::Hud)) Put(&out, "D1_VR_HUD", "0");
        else say(Id::HudSize, "D1_VR_HUD", Hundredth(number(Id::HudSize)));
        say(Id::Lean, "D1_VR_LEAN", Hundredth(number(Id::Lean)));
        say(Id::World, "D1_VR_WORLD_SCALE", Hundredth(number(Id::World)));
        say(Id::Shows, "D1_VR_WINDOW", settings::Value(ini, Id::Shows));
        say(Id::EyeShape, "D1_VR_EYE", "2688x2880");  // it wins over the resolution
    }
    say(Id::Window, "D1_FULLSCREEN", settings::Value(ini, Id::Window));
    say(Id::Smooth, "D1_NATIVE_INTERP", "1");
    say(Id::Enlarge, "D1_FSR", "0");
    say(Id::Sharpness, "D1_FSR_SHARPNESS", Hundredth((100 - number(Id::Sharpness)) * 100 / 80));  // RCAS' stops: 0 is the sharpest, 0.25 the game's own
    say(Id::Overlay, "D1_OVERLAY", "1");
    say(Id::Look, "D1_MOUSE_LOOK_SENS", Hundredth(number(Id::Look)));
    say(Id::Aim, "D1_MOUSE_ADS_SENS", Hundredth(number(Id::Aim)));
    say(Id::Invert, "D1_MOUSE_INVERT_Y", "1");
    say(Id::Prompts, "D1_KBM_PROMPTS", "1");
    say(Id::Language, "D1_LAUNCHER_LANGUAGE", settings::Value(ini, Id::Language));
    if (!settings::IsOn(ini, Id::Discord)) Put(&out, "D1_LAUNCHER_DISCORD", "0");
    for (const auto& [name, value] : more) {
        if (Allowed(name)) Put(&out, name, value);
    }
    return out;
}

inline std::string Lines(const Pairs& pairs) {
    std::string text;
    for (const auto& [name, value] : pairs) text += name + "=" + value + "\n";
    return text;
}

// launcher.ini's lines "D1_...=": settings of the game that have no switch of their own here (native/README.md lists them).
inline Pairs OwnLines(std::string_view ini) {
    Pairs out;
    while (!ini.empty()) {
        const size_t end = ini.find('\n');
        std::string_view name, value;
        if (ini::SplitLine(ini.substr(0, end), name, value) && Allowed(name)) Put(&out, std::string(name), std::string(value));
        if (end == std::string_view::npos) break;
        ini.remove_prefix(end + 1);
    }
    return out;
}

// The profile that goes over the session's own: d1-native-run.py's guardian_profile. `name`: the run's.
inline std::string Profile(std::string_view ini, const std::string& name, bool ownPlace = false) {
    using settings::Id;
    const int whose = settings::Now(ini, Id::Guardian), who = settings::Now(ini, Id::Who);
    std::string text = std::string("@include session-") + (settings::Now(ini, Id::Begin) ? "tower" : "base") + ".env\n\n[server]\n";
    text += "?D1_MISSION1_SHIP_GRANT=1\n?D1_MESSAGES_SEEN=1\n";
    if (whose != settings::kOwn) {
        text += "?D1_STORE_DIR=${STAGING}/player-store-" + name + "\n?D1_CREATE_IF_NEW=" + (whose == settings::kNew ? "1" : "") + "\n";
        if (whose == settings::kGeared) text += "?D1_STORE_SEED_COMPLETED=164,165,229\n";
    } else if (ownPlace) {
        text += "?D1_STORE_DIR=${STAGING}/player-store\n";
    }
    if (who != settings::kNobody) {
        text += "?D1_MM_MIN_PLAYERS=1\n?D1_MM_START_WAIT_S=5\n";
        if (settings::IsOn(ini, Id::Friends)) text += "?D1_BOT_FRIENDS=${STAGING}/bot-friends.json\n";
        // A chat that never leaves this PC. Not before the servers here know D1_BOT_TALK: until then D1_CHAT=1 takes the friends list away (bot_friends.rs).
        if (!settings::Of(Id::Talk).waits && settings::Now(ini, Id::Talk)) text += "?D1_BOT_TALK=${STAGING}/bot-talk.jsonl\n?D1_CHAT=1\n?D1_CHAT_BIND=127.0.0.1:31318\n";
        text += "?D1_AH_PUBLIC_AMBIENT=1\n";  // both ways to have them play on patrol too
    }
    return text;
}
// Where the profile has to lie: the start script takes it from the folder of the session's own ones, by a name without a blank.
inline std::string ProfileFile(const Folders& at, const std::string& name) { return at.root + "\\tools\\launcher\\." + name + "-guardian.env"; }

// The environment of everything we start: this program's own without a trace of another start's settings, and ours.
inline Pairs Environment(const Pairs& parent, const Folders& at, const std::string& profile) {
    Pairs out;
    for (const auto& [name, value] : parent) {
        std::string upper = name;
        for (char& c : upper) c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
        if (upper.starts_with("D1_") || upper.starts_with("CB_")) continue;
        out.emplace_back(name, upper == "PATH" ? at.root + "\\bin\\pwsh;" + value : value);
    }
    Put(&out, "D1_GAME", at.game);
    Put(&out, "D1_LAUNCHER_NATIVE", "1");
    Put(&out, "D1_SHADPS4", at.Native());
    Put(&out, "D1_LAUNCHER_SERVERS", "this-pc");
    Put(&out, "D1_NO_ERROR_BOX", "1");
    Put(&out, "D1_SERVER_BIN", at.Servers());
    if (!at.work.empty()) {  // what the AI players remember goes there as well (people.py home)
        Put(&out, "D1_PATHS_CONFIG", at.work + "\\paths.json");
        Put(&out, "CB_PEOPLE_FILE", at.work + "\\people\\people.json");
    }
    if (!profile.empty()) Put(&out, "D1_LAUNCHER_PROFILE", profile);
    return out;
}

using Words = std::vector<std::string>;

inline Words StartWords(const Folders& at, std::string_view ini, const std::string& name, const std::string& settingsFile, bool dryRun) {
    Words words = {at.Shell(), "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", at.Script(), "-Session", settings::Value(ini, settings::Id::Begin), "-Name", name, "-Settings", settingsFile,
                   "-Minutes", "0"};
    if (dryRun) words.push_back("-DryRun");
    return words;
}
// A script of the release's own setup, asked for one thing: its checks, or to make what the servers read out of the game.
inline Words SetupWords(const Folders& at, const std::string& settingsFile, bool make) {
    Words words = {at.Shell(), "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", at.root + "\\tools\\ps4_setup\\d1-tester-setup.ps1", "-Json", "-Settings", settingsFile};
    if (make) words.push_back("-MakeManifest");
    return words;
}
inline Words PathWords(const Folders& at, const char* which) {
    return {at.Shell(), "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", at.root + "\\tools\\ps4_setup\\D1Paths.ps1", which};
}

// --- The AI players ------------------------------------------------------------------------------------------------------------------------

inline Words BotsWords(const Folders& at) { return {at.Python(), at.Bots() + "\\bodylab\\matchbots.py", "keys", "people"}; }

// What goes over their own mod.json (matchbots.py mod_cfg). Friends: only your crew is about.
inline std::string BotsChoices(std::string_view ini) {
    using settings::Id;
    const bool all = settings::Now(ini, Id::Who) == settings::kEverywhere;
    const int crew = settings::Now(ini, Id::Crew);
    return "{\"crew\": " + std::to_string(crew) + ", \"match_people\": " + std::to_string(settings::Now(ini, Id::Match)) + ", \"tower_people\": " + std::to_string(all ? settings::Now(ini, Id::Tower) : crew) +
           ", \"patrol_strangers\": " + std::to_string(all ? settings::Now(ini, Id::Strangers) : 0) + "}\n";
}
inline const char* BotsMix(std::string_view ini) {  // people.py mix
    static constexpr const char* kMix[] = {"sweat:0.2,casual:2.5", "", "sweat:4,casual:0.2"};
    return kMix[settings::Now(ini, settings::Id::Skill)];
}

// Over the environment of the start (d1-native-run.py bots_command).
inline Pairs BotsEnvironment(Pairs env, const Folders& at, std::string_view ini, const std::string& staging, const std::string& choicesFile) {
    using settings::Id;
    Put(&env, "D1_RUN_STAGING", staging);
    Put(&env, "D1_SHAD_LOG", at.Log());
    Put(&env, "CB_PVE_BOTS", "1");
    Put(&env, "D1_SERVER_BIN", at.Servers());
    Put(&env, "D1_NODE", at.root + "\\bin\\node\\node.exe");
    Put(&env, "D1_UNPACKER", at.root + "\\tools\\script-host\\tools\\unpack.mjs");
    Put(&env, "CB_SETTINGS", choicesFile);
    Put(&env, "CB_FRIENDS", settings::IsOn(ini, Id::Friends) ? "1" : "0");
    if (!settings::Of(Id::Talk).waits) Put(&env, "CB_TALK", settings::Value(ini, Id::Talk));
    if (const std::string mix = BotsMix(ini); !mix.empty()) Put(&env, "CB_PEOPLE_MIX", mix);
    if (settings::IsOn(ini, Id::Goals)) Put(&env, "CB_MIND", "1");
    return env;
}

// --- The last look -------------------------------------------------------------------------------------------------------------------------

// Empty: every setting and every variable keeps the session on this PC. Else what does not; then nothing is started.
inline std::string Check(const Pairs& settings, const Pairs& env) {
    if (Get(settings, "D1_SERVERS") != "local") return "the settings do not name the servers on this PC";
    for (const auto& [name, value] : settings) {
        if (name != "D1_SERVERS" && !Allowed(name)) return name + " is not a setting this launcher hands on";
        if (value.find_first_of("\r\n") != std::string::npos) return name + " has more than one line";
    }
    if (Get(env, "D1_LAUNCHER_SERVERS") != "this-pc") return "the environment does not name the servers on this PC";
    for (const auto& [name, value] : env) {
        if (name.find("RELAY") != std::string::npos && name.starts_with("D1_")) return name + " would lead to other servers";
        if (name == "D1_PLAYTRACE") return "a play trace is never kept";
    }
    return {};
}

}  // namespace app::plan
