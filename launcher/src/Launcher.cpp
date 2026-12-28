// SPDX-License-Identifier: GPL-2.0-or-later
// The program: its command line. Without a word it opens the window (kit/, Pages.cpp); the words are for terminals, tests and its own second program:
//
//   --start                       a whole session without a window: looks, starts, watches, ends what it started. It says each step and stays until
//                                 the game has ended. Exit code: 0 good, 1 it ended badly, 2 it did not start.
//   --dry-run                     looks and says what a start would do, with the release's own start script asked the same. Starts nothing.
//   --stop                        ends the session that is on.
//   --check                       prints the checks of the System page. Exit code 1: something stops a start.
//   --report                      makes the report and says where it lies.
//   --page NAME                   opens the window there.
//   --shot NAME FILE.png [--percent 150] [--tall] [--size 720x480]     draws a page into a picture, with made-up values. Reads, starts and changes nothing.
//   --home FOLDER                 with any of them: that folder in place of the launcher's own in %LOCALAPPDATA%.
//   --headset LOADER              its own second program: asks whether a headset is there (Headset.h).
//
// The programs it starts, and how they are ended: Session.h. What one start hands on: Plan.h.
#include <windows.h>

#include <shellapi.h>

#include <string>
#include <vector>

#include "Checks.h"
#include "Facts.h"
#include "Headset.h"
#include "Report.h"
#include "Session.h"
#include "Shell.h"
#include "Win.h"
#include "name.h"

using namespace app;

namespace {

int PrintChecks() {
    const std::string ini = facts::ReadIni();
    const facts::Where where = facts::FromIni(ini);
    checks::Facts f;
    facts::Quick(where, ini, &f);
    f.ours = session::Read().on;
    if (!f.ours) facts::Script(where, &f);
    const std::vector<checks::Check> all = checks::WorstFirst(checks::Checks(f));
    for (const checks::Check& c : all) {
        static constexpr const wchar_t* kWord[] = {L"ok    ", L"wait  ", L"note  ", L"STOP  "};
        win::Print(kWord[static_cast<int>(c.degree)] + c.name + L": " + c.line);
    }
    return checks::FirstStop(all) ? 1 : 0;
}

int MakeReport() {
    const report::Made made = report::Make(facts::FromIni(facts::ReadIni()), session::Read().run, facts::Collect());
    win::Print(made.ok ? made.zip : made.why);
    return made.ok ? 0 : 1;
}

}  // namespace

int WINAPI wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    enum { Window, Start, DryRun, Stop, Check, Report, Headset, Shot, Wrong } what = Window;
    bool fromWindow = false;
    std::wstring loader, unknown;
    ui::ShellWords words;
    for (int i = 1; argv && i < argc; ++i) {
        const std::wstring word = argv[i];
        const auto next = [&] { return i + 1 < argc ? std::wstring(argv[++i]) : std::wstring(); };
        if (word == L"--start") what = Start;
        else if (word == L"--from-window") fromWindow = true;
        else if (word == L"--dry-run") what = DryRun;
        else if (word == L"--stop") what = Stop;
        else if (word == L"--check") what = Check;
        else if (word == L"--report") what = Report;
        else if (word == L"--headset") what = Headset, loader = next();
        else if (word == L"--home") win::SetHome(next());
        else if (word == L"--page") words.page = next();
        else if (word == L"--shot") what = Shot, words.page = next(), words.picture = next();
        else if (word == L"--percent") words.percent = _wtoi(next().c_str());
        else if (word == L"--tall") words.tall = true;
        else if (word == L"--size") {
            if (swscanf_s(next().c_str(), L"%dx%d", &words.width, &words.height) != 2) words.width = words.height = 0;
        } else {
            what = Wrong, unknown = word;
            break;
        }
    }
    LocalFree(argv);
    if (what != Window) win::OpenOutput();
    switch (what) {
        case Headset: return win::StopLog(), headset::Child(loader);
        case Start: return session::Keep({fromWindow, false});
        case DryRun: return session::Keep({false, true});
        case Stop: return session::Stop() ? 0 : (win::Print(L"There is no session to end."), 1);
        case Check: return PrintChecks();
        case Report: return MakeReport();
        case Wrong: return win::Print(L"There is no word \"" + unknown + L"\". The words: --start --dry-run --stop --check --report --page --shot --home"), 2;
        case Shot: {
            win::StopLog();  // it changes nothing, not even the log
            if (words.picture.empty()) return win::Print(L"--shot NAME FILE.png"), 2;
            const std::wstring said = ui::ShotPage(words);
            win::Print(said.empty() ? L"Drawn: " + words.picture : said);
            return said.empty() ? 0 : 1;
        }
        default: return ui::RunShell(instance, words);
    }
}
