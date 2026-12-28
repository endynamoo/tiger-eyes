// SPDX-License-Identifier: GPL-2.0-or-later
// What a player can choose, in one list: its name, its line in launcher.ini, what it may be and what it is without a line. The pages draw it
// (SettingsPage.h), Plan.h turns it into the game's own settings. The way of keeping it is the model's (RubiconVR, src/launcher/Settings.h):
// a choice that says what would be so anyway is taken out again, so a better default reaches everybody later. No Windows code:
// tests/settings_selftest.cpp, and tests/plan_selftest.cpp for what comes of each.
//
// There is no setting for a server of somebody else's: AI players and a changed game belong on this PC, and nowhere here is a way to say otherwise.
#pragma once

#include <algorithm>
#include <climits>
#include <iterator>
#include <string>
#include <string_view>

#include "kit/Ini.h"

namespace app::settings {

enum class On { Play, Players, Vr, Graphics, Controls, Guardian };
enum class Kind { Switch, Choice, List, Number };

enum class Id {
    Mode, Begin, Language, Discord,                                        // Play
    Who, Skill, Match, Crew, Strangers, Tower, Friends, Talk, Goals,       // Players
    Turning, Turn, Snap, GunAim, Dot, AimHelp, Pads, Vibration, Hand,      // Vr: what the hands do
    Hud, HudSize, ScreenWidth, ScreenDistance, Lean, World, Shows,         // Vr: the picture
    Eyes, EyeShape, Muzzle,                                                // Vr: to try
    Size, Window, Rate, Smooth, Enlarge, Sharpness, Overlay,               // Graphics
    Look, Aim, Invert, Prompts,                                            // Controls
    Guardian,                                                              // Guardian
    Count
};

struct Setting {
    Id id;
    On page;
    const wchar_t* name;
    const char* key;                 // in launcher.ini
    Kind kind;
    int normal;                      // a switch: 0 or 1; a choice: which one; a number: itself
    const wchar_t* line;             // what it does, one sentence
    const wchar_t* words[7] = {};    // of a choice, as they are read
    const char* values[7] = {};      // and as they are written
    int least = 0, most = 100, step = 1;
    const wchar_t* unit = L"";
    bool test = false;               // the flask: not proven in the game yet
    // This tree cannot do it yet, or it has not been let out: the page shows it and says so, it cannot be changed, what launcher.ini says of it does not
    // count, and nothing of it is handed on. tests/test_own_launcher.py tells when a mark can go.
    bool waits = false;
};

// Both eyes out of one frame (D1_VR=3). Built, and not yet in a headset. Once it has proved itself there: true, and nothing else. Then Stereo means that,
// and the eyes in turn (D1_VR=2) are what somebody can go back to under "To try".
inline constexpr bool kBothEyesAtOnce = false;

inline constexpr Setting kSettings[] = {
    // --- Play
    {Id::Mode, On::Play, L"Play mode", "play.mode", Kind::Choice, 0, L"", {L"Monitor", L"Cinema", L"Stereo"}, {"monitor", "cinema", "stereo"}},
    {Id::Begin, On::Play, L"Begin", "play.begin", Kind::Choice, 0, L"In orbit, as the game does, or with the short way to the Tower.", {L"Orbit", L"Tower"}, {"orbit", "tower"}},
    {Id::Language, On::Play, L"Language", "play.language", Kind::List, 0, L"The game's texts, and its voices where your copy has them.",
     {L"English", L"Deutsch", L"Espa\u00F1ol", L"Fran\u00E7ais", L"Italiano", L"\u65E5\u672C\u8A9E", L"Portugu\u00EAs"}, {"1", "4", "3", "2", "5", "0", "17"}},
    {Id::Discord, On::Play, L"Discord", "play.discord", Kind::Switch, 0, L"The game tells the Discord program on this PC what you play. Off, it tells it nothing."},

    // --- AI players
    {Id::Who, On::Players, L"AI players", "players.who", Kind::Choice, 0, L"", {L"Off", L"Friends", L"Everywhere"}, {"off", "friends", "all"}},
    {Id::Skill, On::Players, L"Skill", "players.skill", Kind::Choice, 1, L"Who turns up: more who play for fun, a mix, or more who play to win.", {L"Calm", L"Mixed", L"Hard"}, {"calm", "mixed", "hard"}},
    {Id::Match, On::Players, L"In a match", "players.match", Kind::Number, 11, L"The most of them in one Crucible match. The game type may take fewer.", {}, {}, 1, 11, 1},
    {Id::Crew, On::Players, L"Crew", "players.crew", Kind::Number, 2, L"So many of your crew come along where there is room for more than a fireteam.", {}, {}, 0, 5, 1},
    {Id::Strangers, On::Players, L"On patrol", "players.patrol", Kind::Number, 9, L"Others who are out there when you are.", {}, {}, 0, 9, 1},
    {Id::Tower, On::Players, L"In the Tower", "players.tower", Kind::Number, 15, L"People who walk about, look round and shop.", {}, {}, 0, 15, 1},
    {Id::Friends, On::Players, L"Friends list", "players.friends", Kind::Switch, 1, L"Twelve of them are in the game's own roster, and come when you invite them.", {}, {}, 0, 1, 1, L"", true},
    // Waits for branch study-talk (CB_TALK in matchbots.py, D1_BOT_TALK in d1-responder). When that is merged and the mark goes, take over what
    // d1-native-run.py's no_talk looks at too: older servers with D1_CHAT=1 lose the friends list.
    {Id::Talk, On::Players, L"Chat", "players.talk", Kind::Choice, 2, L"They write in the game's chat, and answer you. Switch it on once in the game: F10, Mods, Chat.", {L"Off", L"Crew", L"All"}, {"off", "crew", "all"}, 0, 0, 1, L"", true, true},
    {Id::Goals, On::Players, L"Goals", "players.goals", Kind::Switch, 0, L"In strikes and on patrol they decide for themselves what matters most just now.", {}, {}, 0, 1, 1, L"", true},

    // --- VR (native/README.md, "VR headsets"). Smooth turning at 120 and vibration at 100 are what was played with and found good (27 Dec). Not here, because
    // they are for measuring: D1_VR_MAX_FOV and D1_VR_FRUSTUM.
    {Id::Turning, On::Vr, L"Turning", "vr.turning", Kind::Choice, 0, L"Smooth follows the stick. Snap turns you in steps, which is easier on the stomach.", {L"Smooth", L"Snap"}, {"smooth", "snap"}},
    {Id::Turn, On::Vr, L"Speed", "vr.turn", Kind::Number, 120, L"Of smooth turning, in degrees a second.", {}, {}, 30, 360, 10, L"\u00B0"},
    {Id::Snap, On::Vr, L"Step", "vr.snap", Kind::Choice, 1, L"How far one push of the stick turns you.", {L"30\u00B0", L"45\u00B0", L"60\u00B0", L"90\u00B0"}, {"30", "45", "60", "90"}, 0, 0, 1, L"", true},
    {Id::GunAim, On::Vr, L"Aim", "vr.aim", Kind::Choice, 0, L"Hand: the gun points where the controller does, and your head looks around freely. Head: the gun goes where you look.", {L"Hand", L"Head"}, {"hand", "head"}, 0, 0, 1, L"", true},
    {Id::Dot, On::Vr, L"Red mark", "vr.mark", Kind::Switch, 1, L"Where the barrel's line ends. The game's own crosshair stays in the middle of your view and says nothing about the gun."},
    {Id::AimHelp, On::Vr, L"Aim help", "vr.aimhelp", Kind::Switch, 1, L"The game bends your shots a little towards enemies, as it does for a gamepad."},
    {Id::Vibration, On::Vr, L"Vibration", "vr.vibration", Kind::Number, 100, L"Of the headset's controllers. 0 is off.", {}, {}, 0, 400, 25, L" %"},
    {Id::Hand, On::Vr, L"Gun hand", "vr.hand", Kind::Choice, 0, L"Left swaps everything the two controllers do.", {L"Right", L"Left"}, {"right", "left"}, 0, 0, 1, L"", true},
    {Id::Pads, On::Vr, L"Headset's controllers", "vr.controllers", Kind::Switch, 1, L"Off, they do nothing in the game. A gamepad, mouse and keyboard work either way."},
    // The interface's size follows the runner's own default (d1hud.c): see Normal below.
    {Id::Hud, On::Vr, L"Interface", "vr.hud", Kind::Switch, 1, L"Health, ammunition, radar and the rest. Off, there is none of it in Stereo."},
    {Id::HudSize, On::Vr, L"Its size", "vr.hudsize", Kind::Number, 100, L"Smaller brings it from the picture's edges towards the middle, where you see it without turning your eyes.", {}, {}, 20, 100, 5, L" %", true},
    {Id::ScreenWidth, On::Vr, L"Width", "vr.width", Kind::Number, 300, L"How wide the screen is.", {}, {}, 100, 1000, 25, L" cm"},
    {Id::ScreenDistance, On::Vr, L"Distance", "vr.distance", Kind::Number, 250, L"How far away it stands.", {}, {}, 100, 1000, 25, L" cm"},
    {Id::Lean, On::Vr, L"Leaning", "vr.lean", Kind::Number, 50, L"How far your head may move away from the game's camera.", {}, {}, 0, 150, 10, L" cm", true},
    {Id::World, On::Vr, L"World", "vr.world", Kind::Number, 100, L"Larger or smaller than life, if people and doors look wrong.", {}, {}, 50, 200, 5, L" %", true},
    {Id::Shows, On::Vr, L"Your monitor shows", "vr.window", Kind::Choice, 0, L"One eye, steady and cut to the window's shape. Whole is all of its picture, stretched. Both stand side by side.",
     {L"Eye", L"Whole", L"Both"}, {"left", "full", "pair"}},
    {Id::Eyes, On::Vr, L"The two eyes", "vr.eyes", Kind::Choice, kBothEyesAtOnce ? 0 : 1, L"In turn is the older way. At once makes both out of one picture, which is less work.", {L"At once", L"In turn"}, {"once", "turn"}, 0, 0, 1, L"",
     true, !kBothEyesAtOnce},
    {Id::EyeShape, On::Vr, L"Picture in an eye's shape", "vr.eye", Kind::Switch, 0, L"2688 x 2880 in place of the resolution: sharp, and nothing is drawn that nobody sees. Whole menus in it are new.", {}, {}, 0, 1, 1, L"", true},
    {Id::Muzzle, On::Vr, L"Shots from the muzzle", "vr.muzzle", Kind::Switch, 0,
     L"They start at the gun and not at your eye. It changes more than the aim, so it is for servers on this PC only, and this launcher knows no others.", {}, {}, 0, 1, 1, L"", true},

    // --- Graphics
    {Id::Size, On::Graphics, L"Resolution", "graphics.size", Kind::Choice, 0, L"How large the game draws its picture. This costs the most.",
     {L"Auto", L"1080p", L"1440p", L"4K"}, {"auto", "1920x1080", "2560x1440", "3840x2160"}},
    {Id::Window, On::Graphics, L"Window", "graphics.window", Kind::Choice, 0, L"F11 changes it while you play.", {L"Window", L"Full"}, {"off", "borderless"}},
    {Id::Rate, On::Graphics, L"Frame rate", "graphics.rate", Kind::Choice, 1, L"The most pictures a second.", {L"30", L"60", L"72", L"120", L"144", L"Max"}, {"30", "60", "72", "120", "144", "0"}},
    {Id::Smooth, On::Graphics, L"In-between pictures", "graphics.smooth", Kind::Switch, 0,
     L"The game thinks 30 times a second as on the console, and more pictures are drawn between its steps.", {}, {}, 0, 1, 1, L"", true},
    {Id::Enlarge, On::Graphics, L"FSR", "graphics.fsr", Kind::Switch, 1, L"Keeps edges clean where the window is larger than the picture."},
    {Id::Sharpness, On::Graphics, L"Sharpness", "graphics.sharpness", Kind::Number, 80, L"Of FSR.", {}, {}, 0, 100, 10, L" %"},
    {Id::Overlay, On::Graphics, L"Numbers", "graphics.overlay", Kind::Switch, 0, L"Frame rate and frame times in the corner of the picture."},

    // --- Controls
    {Id::Look, On::Controls, L"Looking", "controls.look", Kind::Number, 100, L"How far the mouse turns you.", {}, {}, 10, 400, 10, L" %"},
    {Id::Aim, On::Controls, L"Aiming", "controls.aim", Kind::Number, 75, L"The same while you aim, as a part of it.", {}, {}, 10, 200, 5, L" %"},
    {Id::Invert, On::Controls, L"Inverted", "controls.invert", Kind::Switch, 0, L"Mouse forward looks down."},
    {Id::Prompts, On::Controls, L"Key pictures", "controls.prompts", Kind::Switch, 0, L"The game's hints show your keys when you touch the keyboard, and the controller's buttons when you touch that."},

    // --- Guardian
    {Id::Guardian, On::Guardian, L"Guardian", "guardian.who", Kind::Choice, 0, L"", {L"Yours", L"Geared", L"Fresh"}, {"own", "geared", "new"}},
};
static_assert(std::size(kSettings) == static_cast<size_t>(Id::Count));

inline const Setting& Of(Id id) {
    for (const Setting& s : kSettings) {
        if (s.id == id) return s;
    }
    return kSettings[0];
}

inline int Words(const Setting& s) {
    int n = 0;
    while (n < static_cast<int>(std::size(s.words)) && s.words[n]) ++n;
    return n;
}

int Normal(std::string_view ini, const Setting& s);

// What is so now. A line that says nothing sensible does not count.
inline int Now(std::string_view ini, const Setting& s) {
    const auto line = ini::Get(ini, s.key);
    const int normal = Normal(ini, s);
    if (!line || s.waits) return normal;
    if (s.kind == Kind::Switch) return *line == "on" ? 1 : *line == "off" ? 0 : normal;
    if (s.kind == Kind::Number) {
        const int n = ini::GetInt(ini, s.key, INT_MIN);
        return n < s.least || n > s.most ? normal : n;
    }
    for (int i = 0; i < Words(s); ++i) {
        if (*line == s.values[i]) return i;
    }
    return normal;
}
inline int Now(std::string_view ini, Id id) { return Now(ini, Of(id)); }
inline bool IsOn(std::string_view ini, Id id) { return Now(ini, id) != 0; }
inline const char* Value(std::string_view ini, Id id) { return Of(id).values[Now(ini, id)]; }  // of a choice

// What it is without a line. For all but one that is `normal`; the interface is 70 % by itself in a picture of an eye's shape, whose sides are near, and
// as large as the game has it in a wide one. The same rule as the runner's (native/src/d1hud.c), so the page shows what is so.
inline int Normal(std::string_view ini, const Setting& s) { return s.id == Id::HudSize && IsOn(ini, Id::EyeShape) ? 70 : s.normal; }

inline std::string Choose(std::string_view ini, const Setting& s, int value) {
    if (s.waits) return std::string(ini);
    if (value == Normal(ini, s)) return ini::Unset(ini, s.key);
    if (s.kind == Kind::Switch) return ini::Set(ini, s.key, value ? "on" : "off");
    if (s.kind == Kind::Number) return ini::Set(ini, s.key, std::to_string(std::clamp(value, s.least, s.most)));
    return value >= 0 && value < Words(s) ? ini::Set(ini, s.key, s.values[value]) : std::string(ini);
}
inline std::string Choose(std::string_view ini, Id id, int value) { return Choose(ini, Of(id), value); }

inline std::string Defaults(std::string_view ini, On page) {
    std::string out(ini);
    for (const Setting& s : kSettings) {
        if (s.page == page) out = ini::Unset(out, s.key);
    }
    return out;
}

// --- The three ways to play, and who plays with you -----------------------------------------------------------------------------------------

enum Mode { kMonitor, kCinema, kStereo };
inline constexpr const wchar_t* kModeLine[] = {L"The game on your monitor.", L"The same game on a large screen in your headset.", L"You are inside, in 3D. An early version."};
enum Who { kNobody, kFriends, kEverywhere };
inline constexpr const wchar_t* kWhoLine[] = {L"You are alone, as on an empty server.", L"Your crew comes along. Crucible matches are filled.", L"Crew, strangers on patrol, people in the Tower, full matches."};
enum Whose { kOwn, kGeared, kNew };
inline constexpr const wchar_t* kWhoseLine[] = {L"Your own, as you left it.", L"A ready one with good gear, for this session only.", L"A new one from character creation, for this session only."};

// What Auto is. In the headset 4K looks much better than 1080p (seen there, 27 Dec), so it is that where the card has room for it; on the monitor it
// is what the game always had. The limit is our estimate, not a measurement: 4K alone wants more than 1080p by some gigabytes, and VR draws twice.
inline constexpr unsigned long long kRoomFor4K = 10ull << 30;
inline const char* Size(std::string_view ini, unsigned long long cardMemory) {
    const int picked = Now(ini, Id::Size);
    if (picked) return Of(Id::Size).values[picked];
    return Of(Id::Size).values[Now(ini, Id::Mode) != kMonitor && cardMemory >= kRoomFor4K ? 3 : 1];
}

inline bool InHeadset(std::string_view ini) { return Now(ini, Id::Mode) != kMonitor; }

}  // namespace app::settings
