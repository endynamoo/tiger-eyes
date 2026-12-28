// SPDX-License-Identifier: GPL-2.0-or-later
// The pages with the player's choices: Play, Players, VR, Graphics, Controls, Guardian. What is on them is Settings.h's list; here is how they look.
// After RubiconVR's SettingsPages.h (MIT, same author, ../LICENSE-MIT.txt). No Windows code: tests/pages_selftest.cpp presses everything.
#pragma once

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "Desk.h"
#include "kit/Page.h"

namespace app::ui {

class SettingsPage : public Page {
public:
    void Open() override { desk_.Look(); }

protected:
    SettingsPage(Host& host, Desk& desk) : host_(host), desk_(desk) {}

    // One setting of the list. The value that is so now. `line`: in place of its own.
    int One(Kit& kit, settings::Id id, bool enabled = true, const wchar_t* line = nullptr) {
        const settings::Setting& s = settings::Of(id);
        const std::wstring hint = std::wstring(line ? line : s.line) + (s.waits ? L" Not in this version yet." : L"");
        const Mark mark = s.test ? Mark::Test : Mark::None;
        int value = desk_.Now(id);
        bool changed = false;
        kit.Enable(enabled && !desk_.last.on && !s.waits);
        if (s.kind == settings::Kind::Switch) {
            bool on = value != 0;
            changed = kit.Switch(s.name, on, hint, mark), value = on;
        } else if (s.kind == settings::Kind::Number) {
            changed = kit.Number(s.name, value, {s.least, s.most, s.step, s.unit, settings::Normal(desk_.ini, s)}, hint, mark);
        } else if (s.kind == settings::Kind::List) {
            std::vector<Option> options;
            for (int i = 0; i < settings::Words(s); ++i) options.push_back({s.words[i], L""});
            changed = kit.Drop(s.name, value, options, hint, mark);
        } else {
            std::vector<std::wstring> words;
            for (int i = 0; i < settings::Words(s); ++i) words.emplace_back(s.words[i]);
            changed = kit.Choice(s.name, value, words, hint, mark);
        }
        kit.Enable(true);
        if (changed) desk_.Choose(id, value);
        return value;
    }
    // A setting as three cards.
    int Cards(Kit& kit, settings::Id id, const wchar_t* const (&lines)[3], const std::wstring (&feet)[3]) {
        const settings::Setting& s = settings::Of(id);
        std::vector<Card> cards;
        for (int i = 0; i < 3; ++i) cards.push_back({s.words[i], lines[i], feet[i]});
        int picked = desk_.Now(id);
        kit.Space(8);
        kit.Enable(!desk_.last.on);
        if (kit.Cards(picked, cards)) desk_.Choose(id, picked);
        kit.Enable(true);
        return picked;
    }
    void Foot(Kit& kit, settings::On page) {
        kit.Space(20);
        kit.Enable(!desk_.last.on);
        if (kit.Button(L"Default") && desk_.Change([page](std::string ini) { return settings::Defaults(ini, page); })) host_.Say(L"This page is as it comes.");
        kit.Enable(true);
        kit.Space(12);
        kit.Say(desk_.last.on ? L"A session is on. These can be changed when it is over." : L"What you choose here counts from the next start on.", look::kDim, Type::Small);
        kit.Space(8);
    }

    Host& host_;
    Desk& desk_;
};

// --- Play --------------------------------------------------------------------------------------------------------------------------------------------

class PlayPage : public SettingsPage {
public:
    PlayPage(Host& host, Desk& desk) : SettingsPage(host, desk) {}
    const wchar_t* Name() const override { return L"Play"; }

    void Show(Kit& kit) override {
        kit.Title(L"Play", L"How you see the game, and where it begins.");
        kit.Head(L"Play mode");
        const int mode = Cards(kit, settings::Id::Mode, settings::kModeLine, {L"", L"Needs a headset", L"Needs a headset"});
        if (mode != settings::kMonitor) {
            kit.Space(12);
            kit.Row();
            if (kit.Button(L"VR", ButtonKind::Quiet)) host_.Go(L"VR");
            kit.EndRow();
        }
        kit.Head(L"Begin");
        One(kit, settings::Id::Begin);
        One(kit, settings::Id::Language);

        kit.Head(L"Servers", L"They run on this PC, for you alone, and only while you play. Nobody else can reach them, and this launcher knows no others.");
        kit.Space(4);
        const bool on = desk_.last.on;
        if (kit.Fact(desk_.facts.servers.empty() ? Level::Good : Level::Bad, L"State",
                     !desk_.facts.servers.empty() ? L"Some of their files are missing." : on ? (desk_.last.running ? L"Running." : L"Starting.") : L"Off. Play starts them, and they end with the game.",
                     on ? L"Stop" : L""))
            desk_.AskToStop();
        if (on) {
            if (kit.Deed(L"This session's logs", L"What the servers and the game wrote so far.", L"Folder") && !host_.Open(desk_.last.run)) host_.Say(L"There are none yet.");
        }

        kit.Head(L"Others");
        One(kit, settings::Id::Discord);
        Foot(kit, settings::On::Play);
    }
};

// --- AI players ----------------------------------------------------------------------------------------------------------------------------------------

class PlayersPage : public SettingsPage {
public:
    PlayersPage(Host& host, Desk& desk) : SettingsPage(host, desk) {
        if (host.Picture()) {
            desk.friends = {{"LanternLead", "sherpa", "Exo Titan, female, Defender", "on, in orbit", true, 14}, {"QuietOrbit", "grinder", "Awoken Hunter, male, Nightstalker", "on, Tower", true, 9},
                            {"SnapPeek", "sweat", "Human Hunter, male, Gunslinger", "off", false, 3},        {"PocketNova", "casual", "Exo Warlock, female, Voidwalker", "", false, 0}};
        }
    }
    const wchar_t* Name() const override { return L"Players"; }

    void Open() override {
        SettingsPage::Open();
        if (desk_.Now(settings::Id::Who) != settings::kNobody && desk_.friends.empty()) desk_.AskFriends();
    }

    void Show(Kit& kit) override {
        using settings::Id;
        kit.Title(L"AI players", L"Made-up people who play with you, each with a name, a Guardian and a way to play. They exist on this PC only, and never on anybody else's servers.");
        const int before = desk_.Now(Id::Who);
        const int who = Cards(kit, Id::Who, settings::kWhoLine, {L"", L"Early version", L"Early version"});
        if (who != settings::kNobody && before == settings::kNobody && desk_.friends.empty()) desk_.AskFriends();
        const bool any = who != settings::kNobody, all = who == settings::kEverywhere;
        if (any && desk_.facts.looked && (!desk_.facts.bots || !desk_.facts.python || !desk_.facts.numpy)) {
            kit.Space(8);
            kit.Fact(Level::Note, L"Not here", !desk_.facts.bots ? L"Their files are missing, so nobody comes." : L"The Python they run with, or its numpy, is missing, so nobody comes.");
        }

        kit.Head(L"How they play");
        One(kit, Id::Skill, any);
        One(kit, Id::Goals, any);

        kit.Head(L"How many");
        One(kit, Id::Crew, any);
        One(kit, Id::Match, any);
        One(kit, Id::Strangers, all, all ? nullptr : L"Only with Everywhere.");
        One(kit, Id::Tower, all, all ? nullptr : any ? L"Your crew. Others only with Everywhere." : L"Only with Everywhere.");

        kit.Head(L"Friends");
        One(kit, Id::Friends, any);
        One(kit, Id::Talk, any);
        kit.Space(16);
        kit.Say(L"Your crew is whoever comes along wherever you go: up to five. The others come when they have time, and remember what you did together.", look::kDim, Type::Small);
        kit.Space(8);
        if (desk_.friends.empty()) {
            if (desk_.asking) kit.Progress(L"Asking who they are.", -1);
            else kit.Say(!desk_.friendsWhy.empty() ? desk_.friendsWhy : any ? L"Nobody has been asked yet." : L"Choose Friends or Everywhere, and they are listed here.");
        }
        for (size_t i = 0; i < desk_.friends.size(); ++i) {
            const people::Person& p = desk_.friends[i];
            bool crew = p.crew;
            const std::wstring line = people::Line(p);
            kit.Enable(any && !desk_.asking);
            const bool changed = kit.Switch(people::Plain(p.name), crew, line);
            kit.Enable(true);
            if (changed) desk_.SetCrew(i, crew);
        }
        kit.Space(12);
        kit.Row();
        kit.Enable(any && !desk_.asking);
        if (kit.Button(L"Reload")) desk_.AskFriends();
        kit.Enable(true);
        kit.EndRow();
        Foot(kit, settings::On::Players);
    }
};

// --- VR --------------------------------------------------------------------------------------------------------------------------------------------------

class VrPage : public SettingsPage {
public:
    VrPage(Host& host, Desk& desk) : SettingsPage(host, desk) {}
    const wchar_t* Name() const override { return L"VR"; }

    void Show(Kit& kit) override {
        using settings::Id;
        kit.Title(L"VR", L"Through OpenXR, with the headset's program you have.");
        const int mode = One(kit, Id::Mode, true, L"Monitor is without a headset. Cinema is a large screen in it. In Stereo you are inside.");

        kit.Head(L"Headset");
        const checks::Facts& f = desk_.facts;
        const checks::Runtime& r = f.runtime;
        if (kit.Fact(!f.looked ? Level::Wait : r.Whole() ? Level::Good : Level::Bad, L"Program",
                     !f.looked ? L"Looking." : r.json.empty() ? L"None is set as this PC's OpenXR runtime. You set it in that program." : r.Whole() ? r.name + L"." : r.name + L" is set, but its files are gone.",
                     r.Whole() ? L"" : L"Recheck"))
            desk_.Look();
        const checks::Seen& seen = desk_.seen;
        std::wstring line;
        Level level = Level::Wait;
        bool ask = r.Whole() && !desk_.last.on;
        switch (f.answer) {
            case checks::Answer::Found: {
                level = Level::Good, line = f.headset.empty() ? L"Connected." : f.headset + L".";
                if (seen.width) line += L" It asks for " + std::to_wstring(seen.width) + L" x " + std::to_wstring(seen.height) + L" for each eye.";
                break;
            }
            case checks::Answer::Asking: line = L"Asking its program.", ask = false; break;
            case checks::Answer::NoHeadset: level = Level::Note, line = L"None is connected."; break;
            case checks::Answer::NoRuntime: level = Level::Note, line = L"Its program does not run."; break;
            case checks::Answer::Silent: level = Level::Note, line = L"Its program did not answer."; break;
            case checks::Answer::NoLoader: level = Level::Note, line = L"It cannot be asked from here. The game asks it itself."; break;
            default: line = desk_.last.on ? L"The game has it now." : L"Not asked yet: asking wakes its program."; break;
        }
        if (kit.Fact(level, L"Headset", line, ask ? L"Ask" : L"")) desk_.AskHeadset();

        const bool stereo = mode == settings::kStereo, vr = mode != settings::kMonitor;
        kit.Head(L"Turning", L"In Stereo the stick turns your body. Your head looks around by itself.");
        const bool snap = One(kit, Id::Turning, stereo) != 0;
        One(kit, Id::Turn, stereo && !snap);
        One(kit, Id::Snap, stereo && snap);

        kit.Head(L"Controllers", L"What each button does is on the Controls page.");
        const bool pads = One(kit, Id::Pads, vr) != 0;
        One(kit, Id::Vibration, vr && pads);
        One(kit, Id::Hand, vr && pads);

        kit.Head(L"The gun", L"In Stereo, with the headset's controllers. Your head aims with a gamepad, while you sprint, on vehicles and with a sword.");
        const bool byHand = One(kit, Id::GunAim, stereo && pads) == 0;
        One(kit, Id::Dot, stereo && pads && byHand);
        One(kit, Id::AimHelp, stereo && pads && byHand);

        // Here: "Hands", when the runner has it (D1_VR_CARRY, branch native-vr-input): holsters, a second hand, reloading by hand.

        kit.Head(L"The interface", L"In Stereo.");
        const bool hud = One(kit, Id::Hud, stereo) != 0;
        One(kit, Id::HudSize, stereo && hud);

        kit.Head(L"The flat screen", stereo ? L"Menus, films and the view from outside are on it." : L"In Cinema, the whole game.");
        One(kit, Id::ScreenWidth, vr);
        One(kit, Id::ScreenDistance, vr);

        kit.Head(L"The world", desk_.Now(Id::Eyes) ? L"In Stereo. It needs a fast graphics card: every picture is drawn twice." : L"In Stereo. It needs a fast graphics card.");
        One(kit, Id::Lean, stereo);
        One(kit, Id::World, stereo);
        One(kit, Id::Shows, stereo);

        kit.Head(L"To try", L"New, or hardly tried in a headset. Tell how it went.");
        One(kit, Id::EyeShape, stereo);
        One(kit, Id::Eyes, stereo);
        One(kit, Id::Muzzle, stereo && pads && byHand);
        Foot(kit, settings::On::Vr);
    }
};

// --- Graphics ----------------------------------------------------------------------------------------------------------------------------------------------

class GraphicsPage : public SettingsPage {
public:
    GraphicsPage(Host& host, Desk& desk) : SettingsPage(host, desk) {}
    const wchar_t* Name() const override { return L"Graphics"; }

    void Show(Kit& kit) override {
        using settings::Id;
        const bool stereo = desk_.Now(Id::Mode) == settings::kStereo;
        kit.Title(L"Graphics", L"How large and how smooth the picture is.");
        kit.Head(L"Picture");
        const std::wstring size = std::wstring(settings::Of(Id::Size).line) + L" Auto: " + desk_.SizeLine();
        One(kit, Id::Size, true, size.c_str());
        One(kit, Id::Window);
        const bool fsr = One(kit, Id::Enlarge) != 0;
        One(kit, Id::Sharpness, fsr);
        kit.Head(L"Speed");
        One(kit, Id::Rate, !stereo, stereo ? L"In Stereo the headset sets the pace." : nullptr);
        One(kit, Id::Smooth, !stereo, stereo ? L"Always on in Stereo." : nullptr);
        One(kit, Id::Overlay);
        kit.Head(L"In the game");
        kit.Space(8);
        kit.Say(L"F10 opens the game's own panel, with these and more: field of view, volume, every key. What you change there stays, until you change the same thing here.");
        Foot(kit, settings::On::Graphics);
    }
};

// --- Controls --------------------------------------------------------------------------------------------------------------------------------------------------

// What presses what, as the runner comes (native/README.md, "Window and controls"). tests/pages_selftest.cpp holds each line against that table.
struct Press {
    const wchar_t *what, *keys, *pad;
};
inline constexpr Press kPresses[] = {
    {L"Move", L"W A S D", L"left stick"},
    {L"Look", L"mouse", L"right stick"},
    {L"Jump, confirm", L"Space, Enter", L"cross"},
    {L"Sprint", L"Left Shift", L"L3"},
    {L"Crouch, back", L"Left Ctrl, Backspace, Mouse 5", L"circle"},
    {L"Reload, interact", L"R, E, Mouse 4", L"square"},
    {L"Melee", L"C", L"R1"},
    {L"Grenade", L"Q", L"L1"},
    {L"Super", L"F", L"L1 + R1"},
    {L"Switch weapon", L"1, 2, mouse wheel", L"triangle"},
    {L"Heavy weapon", L"hold 3", L"hold triangle"},
    {L"Fire", L"left mouse button", L"R2"},
    {L"Aim", L"right mouse button", L"L2"},
    {L"Character", L"I, or Esc in play", L"Options"},
    {L"Ghost, Director", L"Tab, M", L"touchpad"},
    {L"Emotes", L"arrow keys", L"d-pad"},
    {L"Settings panel", L"F10", L""},
    {L"Full screen", L"F11", L""},
    {L"Screenshot", L"F12", L""},
};

// The headset's own controllers, on foot and in menus (the same README, its table of Touch).
struct Touch {
    const wchar_t *part, *play, *menus;
};
inline constexpr Touch kTouches[] = {
    {L"left stick", L"walk", L"the cursor"},
    {L"right stick", L"look; in stereo, turn", L"as the menu has it"},
    {L"right trigger", L"fire", L"R2"},
    {L"left trigger", L"aim", L"L2"},
    {L"right grip", L"melee", L"next tab"},
    {L"left grip", L"grenade", L"previous tab"},
    {L"both grips", L"super", L""},
    {L"A", L"jump", L"select"},
    {L"B", L"crouch, slide", L"back"},
    {L"X", L"reload; held: use, revive, pick up", L"as the menu says"},
    {L"Y", L"switch weapon; held: heavy weapon", L"details"},
    {L"left stick click", L"sprint", L"L3"},
    {L"right stick click, held 0.8 s", L"the view is recentred", L"the same"},
    {L"right stick click held + X", L"Ghost, Director", L""},
    {L"right stick click held + left stick", L"emotes", L"up, down, left, right"},
    {L"menu button (left), short", L"character screen", L"close"},
};

class ControlsPage : public SettingsPage {
public:
    ControlsPage(Host& host, Desk& desk) : SettingsPage(host, desk) {}
    const wchar_t* Name() const override { return L"Controls"; }

    void Show(Kit& kit) override {
        using settings::Id;
        kit.Title(L"Controls", L"A gamepad is taken as soon as it is there, and works beside mouse and keyboard.");
        kit.Head(L"Mouse");
        One(kit, Id::Look);
        One(kit, Id::Aim);
        One(kit, Id::Invert);
        One(kit, Id::Prompts);

        kit.Head(L"What does what", L"The names on the right are a PlayStation controller's, as the game writes them; on others the button at the same place. Change keys in the game: F10, Controls.");
        kit.Space(4);
        const float w = kit.Width(), first = w * 0.30f, second = w * 0.42f;
        Line(kit, {L"", L"Mouse and keyboard", L"Gamepad"}, first, second, true);
        for (const Press& p : kPresses) Line(kit, p, first, second, false);

        kit.Head(L"In a headset", L"With a Quest's controllers; an Index has the same at its own places. For the gun, the left hand, turning and vibration see VR.");
        kit.Space(4);
        Line(kit, {L"", L"On foot", L"In menus"}, w * 0.36f, w * 0.38f, true);
        for (const Touch& t : kTouches) Line(kit, {t.part, t.play, t.menus}, w * 0.36f, w * 0.38f, false);
        kit.Space(12);
        kit.Row();
        if (kit.Button(L"VR", ButtonKind::Quiet)) host_.Go(L"VR");
        kit.EndRow();
        Foot(kit, settings::On::Controls);
    }

private:
    static void Line(Kit& kit, const Press& p, float first, float second, bool head) {
        const Type type = head ? Type::Head : Type::Body;
        const float w[] = {first - 8, second - 8, kit.Width() - first - second};
        const float h = std::max({kit.canvas().Measure(p.what, Type::Strong, w[0]).h, kit.canvas().Measure(p.keys, type, w[1]).h, kit.canvas().Measure(p.pad, type, w[2]).h});
        const Rect r = kit.Area(h + 9);
        kit.Write(p.what, Type::Strong, {r.x, r.y + 4, w[0], h}, look::kText, Align::Left, true);
        kit.Write(p.keys, type, {r.x + first, r.y + 4, w[1], h}, look::kDim, Align::Left, true);
        kit.Write(p.pad, type, {r.x + first + second, r.y + 4, w[2], h}, look::kDim, Align::Left, true);
        kit.canvas().Fill({r.x, r.Bottom() - look::kHair, r.w, look::kHair}, look::kLineSoft);
    }
};

// --- Guardian --------------------------------------------------------------------------------------------------------------------------------------------------

class GuardianPage : public SettingsPage {
public:
    GuardianPage(Host& host, Desk& desk) : SettingsPage(host, desk) {
        if (host.Picture()) backups_ = {L"20261224-190311", L"20261226-201500", L"20261227-203112"}, picked_ = 2;
    }
    const wchar_t* Name() const override { return L"Guardian"; }
    void Open() override {
        SettingsPage::Open();
        Reload();
    }

    void Show(Kit& kit) override {
        kit.Title(L"Guardian", L"Who you play as. The servers on this PC keep them, in files of yours.");
        kit.Head(L"This time");
        Cards(kit, settings::Id::Guardian, settings::kWhoseLine, {L"", L"Yours is not touched", L"Yours is not touched"});

        kit.Head(L"Yours", L"Project Tiger's own launcher, playing on this PC, uses the same ones.");
        const bool any = !backups_.empty();
        kit.Fact(any ? Level::Good : Level::Wait, L"Backups", any ? std::to_wstring(backups_.size()) + L" kept, the newest from " + When(backups_.back()) + L"." : L"One is made before each start: the first and the ten newest are kept.");
        kit.Enable(any && !desk_.last.on && !busy_);
        std::vector<Option> options;
        for (size_t i = backups_.size(); i-- > 0;) options.push_back({When(backups_[i]), i == 0 && backups_.size() > 1 ? L"The very first one." : L""});
        int at = any ? static_cast<int>(backups_.size()) - 1 - picked_ : 0;
        if (kit.Drop(L"Go back to", at, options, L"The Guardians you have now go to the backups first.")) picked_ = static_cast<int>(backups_.size()) - 1 - at;
        kit.Space(12);
        kit.Row(Align::Right);
        if (kit.Button(L"Restore")) AskRestore();
        kit.EndRow();
        kit.Enable(!desk_.last.on && !busy_);
        if (kit.Deed(L"Start over", L"Your Guardians go to the backups, and the game opens its character creation at the next start.", L"Reset")) AskReset();
        kit.Enable(true);
        if (kit.Deed(L"The backups' folder", L"One folder for each, named by its day and time.", L"Folder") && !host_.Open(host_.Where().data + L"guardian-backups")) host_.Say(L"There are no backups yet.");
        Foot(kit, settings::On::Guardian);
    }

    static std::wstring When(const std::wstring& name) {  // "20261227-203112" -> "27.12.2026 20:31" would be one country's way: the plain one
        return name.size() < 15 ? name : name.substr(0, 4) + L"-" + name.substr(4, 2) + L"-" + name.substr(6, 2) + L" " + name.substr(9, 2) + L":" + name.substr(11, 2);
    }

private:
    void Reload() {
        if (host_.Picture() || !desk_.ways().backups) return;
        backups_ = desk_.ways().backups();
        picked_ = std::max(0, static_cast<int>(backups_.size()) - 1);
    }
    void AskRestore() {
        if (picked_ < 0 || picked_ >= static_cast<int>(backups_.size())) return;
        const std::wstring name = backups_[static_cast<size_t>(picked_)];
        host_.Ask({L"Go back to this one?", L"Your Guardians become what they were on " + When(name) + L". What you have now goes to the backups.", L"Restore", L"Cancel",
                   [this, name] { Do([name, &ways = desk_.ways(), ini = desk_.ini] { return ways.putBack && ways.putBack(ini, name); }, L"Your Guardians are back."); }, {}});
    }
    void AskReset() {
        host_.Ask({L"Start over?", L"Your Guardians go to the backups, and you begin with a new one. You can go back to them here at any time.", L"Reset", L"Cancel",
                   [this] { Do([&ways = desk_.ways(), ini = desk_.ini] { return ways.startOver && ways.startOver(ini); }, L"The next start begins with a new Guardian."); }, {}});
    }
    void Do(std::function<bool()> job, const wchar_t* good) {
        if (host_.Picture() || busy_) return;
        busy_ = true;
        auto ok = std::make_shared<bool>(false);
        host_.Work([ok, job = std::move(job)] { *ok = job(); },
                   [this, ok, good] {
                       busy_ = false;
                       host_.Say(*ok ? good : L"That did not work: is another session using them? Nothing is lost; look into the backups' folder.");
                       Reload();
                       host_.Redraw();
                   });
    }

    std::vector<std::wstring> backups_;  // oldest first
    int picked_ = 0;
    bool busy_ = false;
};

}  // namespace app::ui
