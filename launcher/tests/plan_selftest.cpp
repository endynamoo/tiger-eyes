// SPDX-License-Identifier: GPL-2.0-or-later
// What a start hands on (src/Plan.h): always the servers on this PC, whatever launcher.ini or the environment say; each choice as the game's own
// setting; the profile for each Guardian; the AI players' environment. tests/test_own_launcher.py compares the same with d1-native-run.py.
// Run: build\bin\plan_selftest.exe
//      build\bin\plan_selftest.exe --settings play.mode=stereo graphics.rate=120     the settings file these choices make
//      build\bin\plan_selftest.exe --profile guardian.who=geared                     the profile
#include <cstring>

#include "Plan.h"
#include "check.h"

using namespace app;
using settings::Id;

namespace {

std::string Ini(std::initializer_list<const char*> lines) {
    std::string text;
    for (const char* l : lines) text += std::string(l) + "\n";
    return text;
}
std::string Knob(const std::string& ini, const char* name) { return plan::Get(plan::Settings(ini, plan::OwnLines(ini)), name); }
bool Has(const std::string& text, const char* line) { return ("\n" + text).find(std::string("\n") + line + "\n") != std::string::npos; }

const plan::Folders kAt{"X:\\release", "X:\\game", "", "", "", ""};

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && argv[1][0] == '-') {
        std::string ini;
        for (int i = 2; i < argc; ++i) ini += std::string(argv[i]) + "\n";
        std::fputs((std::strcmp(argv[1], "--profile") == 0 ? plan::Profile(ini, "play-1") : plan::Lines(plan::Settings(ini, plan::OwnLines(ini)))).c_str(), stdout);
        return 0;
    }

    Is(plan::Lines(plan::Settings("")), "D1_SERVERS=local\nD1_LAUNCHER_WIDTH=1920\nD1_LAUNCHER_HEIGHT=1080\nD1_LAUNCHER_DISCORD=0\n", "nothing chosen: the servers on this PC, 1080p, and Discord hears nothing");
    // --- Only this PC
    const std::string evil = Ini({"D1_SERVERS=hosted", "D1_RELAY_URL=wss://x", "D1_LOCAL_RELAY_URL=ws://127.0.0.1:1", "D1_SHADNET_SERVER=x", "D1_PLAYTRACE=x", "D1_TEST_RELAY_URL=x", "D1_ANY_RELAY_KEY=x",
                                  "PATH=x", "d1_lower=x", "D1_VR_MIRROR=1"});
    const plan::Pairs knobs = plan::Settings(evil, plan::OwnLines(evil));
    Check(plan::Get(knobs, "D1_SERVERS") == "local" && knobs.size() == 5 && plan::Get(knobs, "D1_VR_MIRROR") == "1", "lines of launcher.ini that lead elsewhere do not count; a harmless one does");
    const plan::Pairs parent = {{"Path", "C:\\Windows"}, {"D1_SERVERS", "hosted"}, {"D1_LAUNCHER_RELAY_URL", "wss://x"}, {"d1_relay_url", "x"}, {"CB_SHARED_BOTS", "1"}, {"HOME", "X:\\me"}};
    const plan::Pairs env = plan::Environment(parent, kAt, "X:\\profile.env");
    Check(plan::Get(env, "D1_SERVERS").empty() && plan::Get(env, "D1_LAUNCHER_RELAY_URL").empty() && plan::Get(env, "d1_relay_url").empty() && plan::Get(env, "CB_SHARED_BOTS").empty(), "nothing of the game's or the AI players' comes in from outside");
    Check(plan::Get(env, "HOME") == "X:\\me" && plan::Get(env, "Path") == "X:\\release\\bin\\pwsh;C:\\Windows", "the rest stays, with the release's PowerShell first");
    Check(plan::Get(env, "D1_LAUNCHER_SERVERS") == "this-pc" && plan::Get(env, "D1_GAME") == "X:\\game" && plan::Get(env, "D1_SHADPS4") == "X:\\release\\bin\\native" && plan::Get(env, "D1_LAUNCHER_NATIVE") == "1",
          "this PC, the chosen folder, and the runner in place of the emulator");
    const plan::Pairs apart = plan::Environment(parent, {"X:\\release", "X:\\game", "", "", "", "X:\\work"}, "");
    Check(plan::Get(apart, "D1_PATHS_CONFIG") == "X:\\work\\paths.json" && plan::Get(apart, "CB_PEOPLE_FILE") == "X:\\work\\people\\people.json" && plan::Get(env, "CB_PEOPLE_FILE").empty(),
          "another place for the working files takes all of them, and is not there unless somebody says so");
    Check(plan::Check(knobs, env).empty(), "such a plan may go");
    plan::Pairs bad = knobs;
    plan::Put(&bad, "D1_SERVERS", "hosted");
    Check(!plan::Check(bad, env).empty(), "one that names other servers may not");
    bad = env, plan::Put(&bad, "D1_LAUNCHER_RELAY_URL", "wss://x");
    Check(!plan::Check(knobs, bad).empty(), "nor one with a relay in its environment");
    bad = env, plan::Put(&bad, "D1_LAUNCHER_SERVERS", "test");
    Check(!plan::Check(knobs, bad).empty(), "nor one that says it is somewhere else");
    bad = knobs, plan::Put(&bad, "D1_OVERLAY", "1\nD1_SERVERS=hosted");
    Check(!plan::Check(bad, env).empty(), "nor a value with a second line in it");
    bad = env, plan::Put(&bad, "D1_PLAYTRACE", "x");
    Check(!plan::Check(knobs, bad).empty(), "nor one that keeps a trace");

    // --- What each choice becomes
    Check(Knob("", "D1_VR").empty() && Knob("play.mode=cinema\n", "D1_VR") == "1" && Knob("play.mode=stereo\n", "D1_VR") == "2", "the three ways to play");
    Check(Knob("play.mode=stereo\ngraphics.rate=30\n", "D1_FPS") == "0" && Knob("play.mode=cinema\ngraphics.rate=72\n", "D1_FPS") == "72" && Knob("graphics.rate=0\n", "D1_FPS") == "0", "in stereo the headset sets the pace, else the player");
    const std::string vr = Ini({"play.mode=stereo", "vr.width=425", "vr.distance=100", "vr.turn=200", "vr.lean=0", "vr.world=105", "vr.window=pair", "vr.vibration=250", "vr.hand=left", "vr.controllers=off"});
    Check(Knob(vr, "D1_VR_SCREEN_WIDTH") == "4.25" && Knob(vr, "D1_VR_SCREEN_DISTANCE") == "1.00" && Knob(vr, "D1_VR_TURN") == "200" && Knob(vr, "D1_VR_LEAN") == "0.00" &&
              Knob(vr, "D1_VR_WORLD_SCALE") == "1.05" && Knob(vr, "D1_VR_WINDOW") == "pair" && Knob(vr, "D1_VR_RUMBLE") == "2.50" && Knob(vr, "D1_VR_HAND") == "left" && Knob(vr, "D1_VR_INPUT") == "0",
          "VR: metres, degrees, the controllers, and what the monitor shows");
    const std::string smooth = "play.mode=stereo\nvr.snap=60\n", snap = "play.mode=stereo\nvr.turning=snap\nvr.turn=200\n";
    Check(Knob(smooth, "D1_VR_SNAP").empty() && Knob(smooth, "D1_VR_TURN").empty() && Knob(snap, "D1_VR_SNAP") == "45" && Knob(snap, "D1_VR_TURN").empty() && Knob(snap + "vr.snap=90\n", "D1_VR_SNAP") == "90",
          "turning: smooth with a speed, or in steps with an angle");
    Check(plan::Settings("play.mode=stereo\n").size() == 6, "nothing changed: the way it was played and found good");
    const std::string gun = "play.mode=stereo\nvr.aim=head\nvr.mark=off\nvr.aimhelp=off\nvr.muzzle=on\n";
    Check(Knob(gun, "D1_VR_AIM") == "head" && Knob(gun, "D1_VR_DOT") == "0" && Knob(gun, "D1_VR_AIM_HELP") == "0" && Knob(gun, "D1_VR_SHOT") == "gun", "the gun");
    Check(plan::Settings("play.mode=cinema\n" + gun.substr(gun.find('\n') + 1)).size() == 5, "which is in the hand in stereo only");
    const std::string hud = "play.mode=stereo\nvr.hudsize=45\n";
    Check(Knob(hud, "D1_VR_HUD") == "0.45" && Knob(hud + "vr.hud=off\n", "D1_VR_HUD") == "0" && Knob("play.mode=stereo\nvr.eye=on\n", "D1_VR_HUD").empty() && Knob("play.mode=stereo\nvr.eye=on\nvr.hudsize=100\n", "D1_VR_HUD") == "1.00",
          "the interface: its size, none of it, and the runner's own default when nobody chose");
    // Until both eyes at once has proved itself, nothing on a page or in vr.eyes sends it; whoever tests it writes the runner's own line.
    const std::string once = "play.mode=stereo\nvr.eyes=once\n", turn = "play.mode=stereo\nvr.eyes=turn\n";
    Check(Knob("play.mode=stereo\n", "D1_VR") == (settings::kBothEyesAtOnce ? "3" : "2") && Knob(once, "D1_VR") == (settings::kBothEyesAtOnce ? "3" : "2") && Knob(turn, "D1_VR") == "2", "stereo is what has been played");
    Check(Knob("play.mode=stereo\nD1_VR=3\n", "D1_VR") == "3", "D1_VR=3 in launcher.ini is for its first time in a headset");
    Check(Knob("play.mode=stereo\nvr.eye=on\n", "D1_VR_EYE") == "2688x2880" && Knob("play.mode=cinema\nvr.eye=on\nvr.turning=snap\n", "D1_VR_EYE").empty(), "a picture in an eye's shape, in stereo only");
    Check(plan::Get(plan::Settings("play.mode=stereo\n", {}, 24ull << 30), "D1_LAUNCHER_WIDTH") == "3840" && plan::Get(plan::Settings("", {}, 24ull << 30), "D1_LAUNCHER_WIDTH") == "1920", "4K in a headset where the card has room");
    const std::string flat = "play.mode=monitor\n" + vr.substr(vr.find('\n') + 1);
    Check(plan::Settings(flat).size() == 4, "on the monitor none of them is said");
    const std::string all = Ini({"graphics.size=3840x2160", "graphics.window=borderless", "graphics.smooth=on", "graphics.fsr=off", "graphics.sharpness=100", "graphics.overlay=on", "controls.look=150", "controls.aim=50",
                                 "controls.invert=on", "controls.prompts=on", "play.language=4", "play.discord=on"});
    Check(Knob(all, "D1_LAUNCHER_WIDTH") == "3840" && Knob(all, "D1_LAUNCHER_HEIGHT") == "2160" && Knob(all, "D1_FULLSCREEN") == "borderless" && Knob(all, "D1_NATIVE_INTERP") == "1" && Knob(all, "D1_FSR") == "0" &&
              Knob(all, "D1_FSR_SHARPNESS") == "0.00" && Knob("graphics.sharpness=0\n", "D1_FSR_SHARPNESS") == "1.25" && Knob(all, "D1_OVERLAY") == "1",
          "graphics");
    Check(Knob(all, "D1_MOUSE_LOOK_SENS") == "1.50" && Knob(all, "D1_MOUSE_ADS_SENS") == "0.50" && Knob(all, "D1_MOUSE_INVERT_Y") == "1" && Knob(all, "D1_KBM_PROMPTS") == "1", "controls");
    Check(Knob(all, "D1_LAUNCHER_LANGUAGE") == "4" && Knob(all, "D1_LAUNCHER_DISCORD").empty(), "language, and Discord if somebody wants it");
    Check(Knob("graphics.overlay=on\nD1_OVERLAY=0\n", "D1_OVERLAY") == "0", "a line of one's own goes over a choice");

    // --- Whose Guardian, and what the servers do for the AI players
    const std::string own = plan::Profile("", "play-1");
    Is(own, "@include session-base.env\n\n[server]\n?D1_MISSION1_SHIP_GRANT=1\n?D1_MESSAGES_SEEN=1\n", "your own save is left alone");
    const std::string geared = plan::Profile("guardian.who=geared\n", "play-1"), fresh = plan::Profile("guardian.who=new\nplay.begin=tower\n", "play-1");
    Check(Has(geared, "?D1_STORE_DIR=${STAGING}/player-store-play-1") && Has(geared, "?D1_CREATE_IF_NEW=") && Has(geared, "?D1_STORE_SEED_COMPLETED=164,165,229"), "a geared one has a save of its own");
    Check(Has(fresh, "?D1_STORE_DIR=${STAGING}/player-store-play-1") && Has(fresh, "?D1_CREATE_IF_NEW=1") && fresh.starts_with("@include session-tower.env\n") && !Has(fresh, "?D1_STORE_SEED_COMPLETED=164,165,229"),
          "a fresh one as well, and it is made by the player");
    const std::string friends = plan::Profile("players.who=friends\n", "play-1"), alone = plan::Profile("players.who=friends\nplayers.friends=off\n", "play-1");
    Check(Has(friends, "?D1_MM_MIN_PLAYERS=1") && Has(friends, "?D1_BOT_FRIENDS=${STAGING}/bot-friends.json") && Has(friends, "?D1_AH_PUBLIC_AMBIENT=1") && own.find("BOT") == std::string::npos && own.find("MM_") == std::string::npos,
          "the servers know of the AI players when there are some");
    Check(!Has(alone, "?D1_BOT_FRIENDS=${STAGING}/bot-friends.json") && Has(alone, "?D1_MM_MIN_PLAYERS=1"), "without the friends list if you want none");
    Check(Has(plan::Profile("", "play-1", true), "?D1_STORE_DIR=${STAGING}/player-store"), "with another place for the working files the save is there too");

    if (settings::Of(Id::Talk).waits) {
        const std::string chat = "players.who=all\nplayers.talk=all\n";
        const plan::Pairs told = plan::BotsEnvironment(env, kAt, chat, "s", "c");
        Check(plan::Profile(chat, "play-1").find("CHAT") == std::string::npos && plan::Profile(chat, "play-1").find("TALK") == std::string::npos && plan::Get(told, "CB_TALK").empty(),
              "the chat waits: nothing of it is handed on, for these servers would drop the friends list");
    }

    // --- The words
    const plan::Words words = plan::StartWords(kAt, "play.begin=tower\n", "play-1", "X:\\s.env", true);
    std::string line;
    for (const std::string& w : words) line += (line.empty() ? "" : " ") + w;
    Is(line, "X:\\release\\bin\\pwsh\\pwsh.exe -NoProfile -ExecutionPolicy Bypass -File X:\\release\\tools\\launcher\\Start-D1Session.ps1 -Session tower -Name play-1 -Settings X:\\s.env -Minutes 0 -DryRun",
       "the release's own start script, in its own PowerShell");
    Check(line.find("-PlayTrace") == std::string::npos && plan::StartWords(kAt, "", "play-1", "s", false).back() == "0", "never a play trace, and a dry run only when asked");
    Check(plan::ProfileFile(kAt, "play-1") == "X:\\release\\tools\\launcher\\.play-1-guardian.env", "the profile lies where that script takes it from");

    // --- The AI players
    Is(plan::BotsChoices("players.who=all\nplayers.match=7\n"), "{\"crew\": 2, \"match_people\": 7, \"tower_people\": 15, \"patrol_strangers\": 9}\n", "everywhere");
    Is(plan::BotsChoices("players.who=friends\nplayers.crew=3\n"), "{\"crew\": 3, \"match_people\": 11, \"tower_people\": 3, \"patrol_strangers\": 0}\n", "friends: only your crew is about");
    const plan::Pairs bots = plan::BotsEnvironment(env, kAt, "players.who=all\nplayers.skill=hard\nplayers.goals=on\nplayers.friends=off\n", "X:\\staging", "X:\\players.json");
    Check(plan::Get(bots, "D1_RUN_STAGING") == "X:\\staging" && plan::Get(bots, "D1_SHAD_LOG") == kAt.Log() && plan::Get(bots, "CB_PVE_BOTS") == "1" && plan::Get(bots, "CB_SETTINGS") == "X:\\players.json" &&
              plan::Get(bots, "D1_NODE") == "X:\\release\\bin\\node\\node.exe",
          "they know where the game is and what you chose");
    Check(plan::Get(bots, "CB_PEOPLE_MIX") == "sweat:4,casual:0.2" && plan::Get(bots, "CB_MIND") == "1" && plan::Get(bots, "CB_FRIENDS") == "0" && plan::Get(bots, "CB_SHARED_BOTS").empty(), "skill, goals, friends; and never for others to see");
    Check(plan::Get(plan::BotsEnvironment(env, kAt, "players.who=all\n", "s", "c"), "CB_PEOPLE_MIX").empty(), "the usual mix says nothing");
    return Done();
}
