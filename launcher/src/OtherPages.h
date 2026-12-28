// SPDX-License-Identifier: GPL-2.0-or-later
// System, Update, Report and Help. After RubiconVR's (MIT, same author, ../LICENSE-MIT.txt): InstallFlow.h, ReportPage.h, Pages.cpp. No Windows code.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "Desk.h"
#include "Report.h"
#include "kit/Page.h"
#include "name.h"

namespace app::ui {

// --- System: every check with its button ----------------------------------------------------------------------------------------------------------------

class SystemPage : public Page {
public:
    SystemPage(Host& host, Desk& desk, std::function<std::wstring()> parts) : host_(host), desk_(desk), parts_(std::move(parts)) {}
    const wchar_t* Name() const override { return L"System"; }
    void Open() override { desk_.Look(); }

    void Show(Kit& kit) override {
        kit.Title(L"System", L"What a start needs, and what is so on this PC.");
        kit.Space(8);
        checks::Facts f = desk_.facts;
        f.ours = desk_.last.on;
        if (host_.Picture()) f.answer = checks::Answer::NoHeadset, f.ports = {{8080, L"another.exe"}}, f.overlays = {L"RivaTuner Statistics Server"};
        if (!f.looked) {
            kit.Say(L"Looking.");
        } else {
            for (const checks::Check& c : checks::WorstFirst(checks::Checks(f))) {
                if (kit.Fact(checks::Lamp(c.degree), c.name, c.line, checks::Word(c.mend))) desk_.Do(c.mend);
            }
        }
        kit.Space(16);
        kit.Row();
        kit.Enable(!desk_.last.on && !desk_.Looking());
        if (kit.Button(L"Recheck")) desk_.Look(true);
        kit.Enable(true);
        if (kit.Button(L"Copy") && parts_) host_.Say(host_.Copy(Text(f)) ? L"Copied. Paste it where you ask for help." : L"It could not be copied.");
        kit.EndRow();
        kit.Space(6);
        kit.Say(L"Copy takes this list and your PC's parts as text, without your name. Nothing is sent.", look::kDim, Type::Small);

        kit.Head(L"Your game", L"You choose the folder it is in. Nothing in there is changed.");
        kit.Enable(!desk_.last.on);
        if (kit.Deed(L"Folder", f.chosen ? L"Chosen." : L"None chosen yet.", L"Browse")) desk_.Browse();
        kit.Enable(!desk_.last.on && f.gameThere);
        if (kit.Deed(L"Lists for the servers", L"Made once out of your copy. Make them again if a start says that they are old.", L"Prepare")) desk_.Prepare();
        kit.Enable(true);

        kit.Head(L"Taking it out again", L"There is nothing to uninstall: no service, no registry entry, no change to Windows. Delete the folder of the download, and the launcher's own folder with your settings, reports and backups of your Guardian.");
        if (kit.Deed(L"The launcher's folder", L"Settings, logs, reports, backups.", L"Folder")) host_.Open(host_.Where().data);
        kit.Space(8);
    }

private:
    std::wstring Text(const checks::Facts& f) const {
        std::wstring text = std::wstring(own::kName) + L" " + own::kVersion + L" " + own::kCommit + L"\n";
        for (const checks::Check& c : checks::WorstFirst(checks::Checks(f))) {
            static constexpr const wchar_t* kWord[] = {L"ok", L"wait", L"note", L"STOP"};
            text += std::wstring(kWord[static_cast<int>(c.degree)]) + L"  " + c.name + L": " + c.line + L"\n";
        }
        return text + parts_();
    }
    Host& host_;
    Desk& desk_;
    std::function<std::wstring()> parts_;
};

// --- Update ----------------------------------------------------------------------------------------------------------------------------------------------------

class UpdatePage : public Page {
public:
    explicit UpdatePage(Host& host) : host_(host) {}
    const wchar_t* Name() const override { return L"Update"; }

    void Show(Kit& kit) override {
        kit.Title(L"Update", std::wstring(L"You have version ") + own::kVersion + (*own::kCommit ? L" (" + std::wstring(own::kCommit) + L")" : L"") + L".");
        kit.Space(12);
        kit.Say(L"This launcher does not look for a newer one yet, and nothing here goes to the internet by itself. New versions are on the project's page, which opens in your browser.");
        kit.Space(16);
        kit.Row();
        if (kit.Button(L"Releases")) host_.Open(std::wstring(own::kSource) + L"/releases");
        kit.EndRow();
        kit.Space(8);
    }

private:
    Host& host_;
};

// --- Report ----------------------------------------------------------------------------------------------------------------------------------------------------

class ReportPage : public Page {
public:
    ReportPage(Host& host, Desk& desk, std::function<report::Made()> make) : host_(host), desk_(desk), make_(std::move(make)), now_(std::make_shared<Now>()) {
        if (host_.Picture()) {
            now_->made = std::make_unique<report::Made>(report::Made{
                true, std::wstring(own::kShort) + L"-report-20261227-203112.zip", L"", L"",
                {{L"report.txt", L"the summary: what was chosen, how it ended, this PC's parts", 1100}, {L"session.txt", L"how the last session went", 640}, {L"launcher.log", L"what the launcher did", 21000},
                 {L"run/boot/emulator.log", L"the game's own log", 5100000}, {L"players/matchbots.txt", L"what the AI players did", 48000}},
                L"last session: 2026-12-27 20:15: The game crashed after 12 minutes.\nreached: private network, graphics, servers, first picture, title, orbit\ntrouble: the graphics card stopped\n"});
        }
    }
    const wchar_t* Name() const override { return L"Report"; }
    void Open() override { desk_.Look(); }
    bool Calls() const override { return desk_.last.bad && !desk_.last.reported && !desk_.last.on; }

    void Show(Kit& kit) override {
        const runlog::State last = host_.Picture() && !desk_.last.any ? runlog::State{true, false, false, true, false, L"", L"The game crashed after 12 minutes. The graphics card stopped answering.", L"", L"2026-12-27 20:15", L"", L""} : desk_.last;
        kit.Title(L"Report", L"If something went wrong, this shows what, and packs it for whoever can help. Nothing is sent by itself.");
        kit.Head(L"The last time you played");
        const Level level = !last.any || last.on ? Level::Wait : last.bad ? (last.reported ? Level::Note : Level::Bad) : Level::Good;
        kit.Fact(level, last.any ? last.when : L"Nothing yet",
                 !last.any ? L"You have not played with this launcher yet." : last.on ? L"A session is on now." : last.says + (last.bad && last.reported ? L" You made a report of it." : L""));
        if (!last.note.empty() && !last.on) kit.Fact(Level::Note, L"And", last.note);

        kit.Head(L"Problems");
        kit.Enable(!now_->making);
        if (kit.Deed(L"Make a report", L"One zip file on this PC, with the logs and what you chose. You see what is in it before you give it to anybody.", L"Report",
                     last.bad && !last.reported ? ButtonKind::Main : ButtonKind::Plain))
            Begin();
        kit.Enable(true);
        if (kit.Deed(L"Known problems", L"What others have told. Opens in your browser.", L"Issues")) host_.Open(std::wstring(own::kSource) + L"/issues");
        kit.Enable(!last.run.empty() || host_.Picture());
        if (kit.Deed(L"The last session's folder", L"Every log of the servers and the game, as they are: not cleaned.", L"Logs") && !host_.Open(last.run)) host_.Say(L"That folder is not there any more.");
        kit.Enable(true);
        kit.Space(8);
        if (now_->making) kit.Progress(L"Making the report.", -1);
        if (now_->made && !now_->made->ok) kit.Fact(Level::Bad, L"No report", now_->made->why);
        if (now_->made && now_->made->ok) {
            kit.Head(L"What is in it", L"Text files only. Your Windows name, this PC's name, network addresses and the names of your own folders are taken out. Your Guardian and the game's files are never in it. Look "
                                       L"through it before you give it to anybody.");
            kit.Space(8);
            kit.Paper(L"contents", Contents(*now_->made), 220);
            kit.Space(12);
            kit.Row();
            if (kit.Button(L"Open") && !host_.Open(now_->made->zip)) host_.Say(L"The zip could not be opened.");
            if (kit.Button(L"Folder") && !host_.Open(now_->made->folder)) host_.Say(L"The folder could not be opened.");
            if (kit.Button(L"Page")) host_.Open(std::wstring(own::kSource) + L"/issues/new/choose");
            kit.EndRow();
        }
        kit.Space(8);
    }

private:
    struct Now {  // kept by the work under way as well
        std::unique_ptr<report::Made> made;
        bool making = false;
    };
    void Begin() {
        if (host_.Picture() || now_->making || !make_) return;
        now_->making = true, now_->made.reset();
        auto made = std::make_shared<report::Made>();
        host_.Work([made, make = make_] { *made = make(); },
                   [this, now = now_, made] {
                       now->making = false;
                       now->made = std::make_unique<report::Made>(*made);
                       host_.Log(made->ok ? "report: made, " + std::to_string(made->items.size()) + " files; not sent: the player does that" : std::string("report: NOT made"));
                       desk_.Look();
                       host_.Redraw();
                   });
    }
    static std::wstring Size(uint64_t bytes) {
        if (bytes < 1024) return std::to_wstring(bytes) + L" bytes";
        if (bytes < 1024 * 1024) return std::to_wstring((bytes + 512) / 1024) + L" KB";
        return std::to_wstring((bytes + 512 * 1024) / (1024 * 1024)) + L" MB";
    }
    static std::wstring Contents(const report::Made& made) {
        std::wstring text;
        for (const report::Item& i : made.items) text += i.name + L" (" + Size(i.bytes) + L"): " + i.what + L"\n";
        std::wstring summary = made.summary;
        std::erase(summary, L'\r');
        return text + L"\n" + summary;
    }

    Host& host_;
    Desk& desk_;
    std::function<report::Made()> make_;
    std::shared_ptr<Now> now_;
};

// --- Help ------------------------------------------------------------------------------------------------------------------------------------------------------

class HelpPage : public Page {
public:
    explicit HelpPage(Host& host) : host_(host) {}
    const wchar_t* Name() const override { return L"Help"; }

    void Show(Kit& kit) override {
        const std::wstring name = own::kName, upstream = own::kUpstream, source = own::kSource;
        kit.Title(L"Help", L"Where things are, and what this is.");
        kit.Head(L"Something went wrong");
        if (kit.Deed(L"Report", L"How the last session ended, and one file for whoever can help.", L"Report")) host_.Go(L"Report");
        if (kit.Deed(L"The launcher's log", L"What the launcher did at the last starts.", L"Log") && !host_.Open(host_.Where().data + L"launcher.log")) host_.Say(L"There is no log yet: nothing was started.");
        if (kit.Deed(L"Your backups", L"Your Guardians from before each start.", L"Backups") && !host_.Open(host_.Where().data + L"guardian-backups")) host_.Say(L"There are no backups yet.");

        kit.Head(L"About");
        kit.Space(8);
        kit.Say(name + L" " + own::kVersion + (*own::kCommit ? L" (" + std::wstring(own::kCommit) + L")" : L"") + L" is a fan-made project of its own, built on " + upstream + L". It is free and open source: GPL-2.0-or-later. It adds AI players and VR, and what it finds out goes back to " +
                upstream + L".");
        kit.Space(10);
        kit.Say(L"It is unofficial. Bungie and Sony have not made it, do not support it and have nothing to do with it. It contains nothing of the game: you play your own copy, from a folder you choose.");
        kit.Space(10);
        kit.Say(L"Everything runs on this PC. The launcher sends nothing and fetches nothing. It opens a page in your browser when you press a button for it.");
        kit.Space(14);
        kit.Row();
        if (kit.Button(L"Source")) host_.Open(source);
        if (kit.Button(L"Licences") && !host_.Open(host_.Where().launcher + L"THIRD_PARTY_NOTICES.md")) host_.Open(source + L"/blob/main/THIRD_PARTY_NOTICES.md");
        kit.EndRow();

        kit.Head(L"Credits");
        kit.Space(8);
        kit.Say(upstream + L" and its contributors rebuilt the servers, the runner that plays the game without an emulator, and everything this stands on. shadPS4 and its contributors: the emulator that work began with. "
                L"The launcher's window comes from RubiconVR (MIT). With SDL, OpenSSL, the OpenXR loader (The Khronos Group), PowerShell, Node.js, Python and NumPy, each under its own licence.",
                look::kDim, Type::Small);
        kit.Space(12);
        kit.Row();
        if (kit.Button(L"Upstream")) host_.Open(OWN_WIDE(OWN_UPSTREAM_SOURCE));
        kit.EndRow();
        kit.Space(8);
    }

private:
    Host& host_;
};

}  // namespace app::ui
