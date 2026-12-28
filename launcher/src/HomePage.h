// SPDX-License-Identifier: GPL-2.0-or-later
// Home: one big button that says the next thing to do, one sentence under it, the four settings most people want, and a lamp for each thing a start
// needs, with its button. What the button says comes from Checks.h (StandFrom). After RubiconVR's HomePage.h (MIT, same author, ../LICENSE-MIT.txt).
// No Windows code: tests/pages_selftest.cpp presses every stage of it.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "Art.h"
#include "Desk.h"
#include "kit/Page.h"

namespace app::ui {

// What each stage looks like: for `--shot` and for the tests.
inline checks::Facts ExampleFacts() {
    checks::Facts f;
    f.looked = f.scripted = f.loader = f.python = f.numpy = f.bots = f.chosen = f.gameThere = true;
    for (const char* id : {"pwsh", "game", "eboot_pin", "param_sfo", "packages", "modules", "manifest", "eboot_elf", "servers"}) f.rows.push_back({id, true, ""});
    f.runtime = {L"x", true, true, L"Virtual Desktop"};
    f.answer = checks::Answer::Found, f.headset = L"Meta Quest 3";
    f.freeBytes = 200ull << 30, f.drive = L"C:", f.cardMemory = 16ull << 30;
    return f;
}

class HomePage : public Page {
public:
    HomePage(Host& host, Desk& desk, std::wstring name, std::wstring version) : host_(host), desk_(desk), name_(std::move(name)), version_(std::move(version)) {}

    const wchar_t* Name() const override { return L"Home"; }
    void Open() override { desk_.Look(); }
    bool Quiet() { return !Now().SetUp(); }

    // For `--shot Home.<stage>`.
    bool Example(std::wstring_view what) override {
        using settings::Id;
        failed_.clear(), desk_.last = {}, desk_.facts = ExampleFacts(), desk_.ini.clear(), preparing_ = false;
        desk_.ini = settings::Choose(desk_.ini, Id::Mode, settings::kStereo), desk_.ini = settings::Choose(desk_.ini, Id::Who, settings::kEverywhere);
        checks::Facts& f = desk_.facts;
        if (what == L"Looking") f.looked = false;
        else if (what == L"NoGame") f.chosen = f.gameThere = f.scripted = false, f.rows.clear();
        else if (what == L"NotPrepared") f.rows[6].ok = f.rows[7].ok = false;
        else if (what == L"Preparing") f.rows[6].ok = f.rows[7].ok = false, preparing_ = true;
        else if (what == L"Starting") desk_.last.any = desk_.last.on = true, desk_.last.step = L"Starting the servers on this PC.";
        else if (what == L"Running") desk_.last.any = desk_.last.on = desk_.last.running = true;
        else if (what == L"Wrong") f.servers = {L"d1-responder"};
        else if (what == L"NoHeadset") f.answer = checks::Answer::NoHeadset;
        else if (what == L"Crashed") desk_.last.any = desk_.last.bad = true, desk_.last.says = L"The game crashed after 12 minutes.";
        else if (what == L"Monitor") desk_.ini.clear();
        else if (what != L"Ready") return false;
        f.mode = desk_.Now(Id::Mode), f.who = desk_.Now(Id::Who);
        return true;
    }

    Stand Now() {
        Stand s = desk_.Stand();
        if (preparing_) s.stage = Stage::Preparing, s.line = L"Reading your game. You can leave this window open and do something else.", s.big = {L"Prepare", nullptr};
        return s;
    }

    void Show(Kit& kit) override {
        const Stand s = Now();
        const bool wide = kit.Width() >= 640;
        const float text = wide ? kit.Width() - 296 : kit.Width();
        const bool starting = desk_.Starting(), busy = starting || s.stage == Stage::Preparing;
        const bool failed = !failed_.empty() && !busy && !desk_.last.on;
        const std::wstring line = failed ? failed_ : s.line;

        constexpr float kBig = 76;
        const float lineH = kit.canvas().Measure(line, Type::Body, text).h;
        const bool second = !s.second.word.empty();
        const float under = (busy ? 16.0f : 0.0f) + (failed || second ? 14 + look::kButtonH : 0.0f);
        const Rect top = kit.Area(std::max(wide ? 268.0f : 0.0f, 34 + 6 + 18 + 4 + 17 + 30 + kBig + 18 + lineH + under));
        if (wide && kit.Drawing()) {
            const float open = s.SetUp() ? 1.0f : s.stage == Stage::Preparing ? 0.6f : s.stage == Stage::NotPrepared ? 0.4f : 0.0f;
            art::Eye(kit.canvas(), {top.Right() - 260, top.y, 260, 260}, open, s.SetUp() && s.stage != Stage::Wrong && !failed);
        }

        kit.Begin(L"stand", {top.x - 8, top.y - 8, text + 16, top.h + 16}, false, 8, 8);
        kit.Say(name_, look::kText, Type::Title);
        kit.Space(6);
        kit.Say(version_, look::kText, Type::Strong);
        kit.Space(4);
        kit.Say(L"Unofficial. AI players and VR for a game you own.", look::kDim, Type::Small);
        kit.Space(30);

        const bool play = !s.big.press;
        const Rect big = kit.Area(kBig);
        kit.Enable(!busy && (s.big.press || s.stage == Stage::Ready));
        const bool pressed = kit.ButtonAt(s.big.word, {big.x, big.y, std::min(320.0f, big.w), big.h}, ButtonKind::Main, Type::Hero);
        kit.Enable(true);
        kit.Space(18);
        kit.Say(line, busy || failed || s.stage == Stage::NoGame || s.stage == Stage::Wrong ? look::kText : look::kDim);
        if (busy) kit.Space(12), kit.Bar(s.part);
        if (failed) {
            kit.Space(14);
            if (kit.Button(L"Log")) host_.Open(host_.Where().data + L"launcher.log");
        } else if (second) {
            kit.Space(14);
            if (kit.Button(s.second.word) && s.second.press) s.second.press();
        }
        kit.End();

        if (pressed) {
            failed_.clear();
            if (play) failed_ = desk_.Play();
            else s.big.press();
        }
        Settings(kit);  // at every stage, so nothing jumps when the button changes
        Lamps(kit, s);
    }

private:
    // How you play, who with, as whom, and how large the picture is: four tiles, two beside each other or one under the other.
    void Settings(Kit& kit) {
        using settings::Id;
        kit.Space(20);
        const int mode = desk_.Now(Id::Mode), who = desk_.Now(Id::Who), whose = desk_.Now(Id::Guardian), size = desk_.Now(Id::Size);
        const bool eye = mode == settings::kStereo && settings::IsOn(desk_.ini, Id::EyeShape);
        const std::wstring kSizeLine[] = {desk_.SizeLine(), L"Light on the graphics card.", L"Sharper, and nearly twice the work.", L"The sharpest. Four times the work of 1080p."};
        kit.Enable(!desk_.last.on);
        Tile first{Id::Mode, settings::kModeLine[mode], L"VR", {}}, with{Id::Who, settings::kWhoLine[who], L"Players", {}};
        for (int i = 0; i < 3; ++i) {
            first.options.push_back({settings::Of(Id::Mode).words[i], settings::kModeLine[i], i == settings::kStereo});
            with.options.push_back({settings::Of(Id::Who).words[i], settings::kWhoLine[i], i != settings::kNobody});
        }
        Tile as{Id::Guardian, settings::kWhoseLine[whose], nullptr, {}}, large{Id::Size, eye ? std::wstring(L"An eye's shape is used in its place: see VR.") : kSizeLine[size], nullptr, {}};
        for (int i = 0; i < 3; ++i) as.options.push_back({settings::Of(Id::Guardian).words[i], settings::kWhoseLine[i]});
        for (int i = 0; i < settings::Words(settings::Of(Id::Size)); ++i) large.options.push_back({settings::Of(Id::Size).words[i], kSizeLine[i]});
        Pair(kit, first, with);
        kit.Space(look::kGapWide);
        Pair(kit, as, large);
        kit.Enable(true);
        kit.Space(12);
        kit.Say(desk_.last.on ? L"These can be changed when the session is over." : L"They count from the next start on.", look::kDim, Type::Small);
    }

    struct Tile {
        settings::Id id;
        std::wstring line;      // what comes of it
        const wchar_t* page;    // where the rest of it is: a quiet button beside the line; none
        std::vector<Option> options;
    };
    void Pair(Kit& kit, const Tile& a, const Tile& b) {
        const int across = kit.Width() < 600 ? 1 : 2;
        const float w = (kit.Width() - look::kGapWide * static_cast<float>(across - 1)) / static_cast<float>(across);
        const auto more = [&](const Tile& t) { return t.page ? std::ceil(kit.canvas().Measure(t.page, Type::Button).w) + 2 * look::kGap : 0.0f; };
        float under = 28;
        for (const Tile* t : {&a, &b}) under = std::max(under, kit.canvas().Measure(t->line, Type::Small, w - more(*t)).h);
        kit.Grid(across);
        for (const Tile* t : {&a, &b}) {
            const Rect cell = kit.Cell(Kit::TileH() + 6 + under), tile{cell.x, cell.y, cell.w, Kit::TileH()};
            int picked = desk_.Now(t->id);
            const bool test = t->options[static_cast<size_t>(picked)].test;
            if (kit.DropAt(settings::Of(t->id).name, picked, t->options, tile, {.test = test})) desk_.Choose(t->id, picked);
            const float side = w - more(*t);
            kit.Write(t->line, Type::Small, {cell.x, tile.Bottom() + 6, side, kit.canvas().Measure(t->line, Type::Small, side).h}, look::kDim, Align::Left, true);
            kit.Enable(true);  // the way to a page is open during a session too
            if (t->page && kit.ButtonAt(t->page, {cell.Right() - more(*t), tile.Bottom() + 1, more(*t), 28}, ButtonKind::Quiet)) host_.Go(t->page);
            kit.Enable(!desk_.last.on);
        }
        kit.EndGrid();
    }

    void Lamps(Kit& kit, const Stand& s) {
        if (s.findings.empty()) return;
        kit.Head(L"Check");
        kit.Space(10);
        const int count = static_cast<int>(s.findings.size());
        const int across = kit.Width() < 640 ? 2 : count > 4 && count % 4 == 1 ? 3 : std::min(4, count);  // never one alone
        const float w = (kit.Width() - look::kGapWide * static_cast<float>(across - 1)) / static_cast<float>(across);
        kit.Grid(across);
        for (int from = 0; from < count; from += across) {  // each line as high as its own lamps want
            float h = 0;
            bool fixes = false;
            for (int i = from; i < std::min(count, from + across); ++i) {
                const Finding& f = s.findings[static_cast<size_t>(i)];
                h = std::max(h, 22 + kit.canvas().Measure(f.text, Type::Small, w - 24).h);
                fixes = fixes || Fixable(f, s);
            }
            for (int i = from; i < std::min(count, from + across); ++i) {
                const Finding& f = s.findings[static_cast<size_t>(i)];
                const Rect r = kit.Cell(h + (fixes ? look::kButtonH : 0.0f));
                kit.LevelMark({r.x, r.y + 2, 16, 16}, f.level);
                kit.Write(f.name, Type::Strong, {r.x + 24, r.y, r.w - 24, 20}, look::kText);
                kit.Write(f.text, Type::Small, {r.x + 24, r.y + 22, r.w - 24, h - 22}, f.level == Level::Bad ? look::kText : look::kDim, Align::Left, true);
                if (!Fixable(f, s)) continue;
                const float word = std::ceil(kit.canvas().Measure(f.fix, Type::Button).w) + 2 * look::kGap;
                if (kit.ButtonAt(f.fix, {r.x + 24 - look::kGap, r.y + h, word, look::kButtonH}, ButtonKind::Quiet)) f.mend();
            }
        }
        kit.EndGrid();
    }
    // The big button's own word is not said twice.
    static bool Fixable(const Finding& f, const Stand& s) { return !f.fix.empty() && f.mend && f.fix != s.big.word && f.fix != s.second.word; }

    Host& host_;
    Desk& desk_;
    std::wstring name_, version_, failed_;
    bool preparing_ = false;  // an example's
};

}  // namespace app::ui
