// SPDX-License-Identifier: GPL-2.0-or-later
// Every page without a window (src/HomePage.h, SettingsPages.h, OtherPages.h, Desk.h): one word on each button and nothing cut off, in small and large
// windows and at every stage; and what the buttons do, with a disk and a Windows of the test's own. Run: build\bin\pages_selftest.exe
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "HomePage.h"
#include "OtherPages.h"
#include "SettingsPages.h"
#include "check.h"
#include "fakes.h"
#include "kit/ShellFrame.h"

using namespace app;
using namespace app::ui;
using settings::Id;

namespace {

std::string plain(const std::wstring& text) {
    std::string out;
    for (const wchar_t c : text) out += c < 128 ? static_cast<char>(c) : '?';
    return out;
}

const Size kSizes[] = {{look::kWindowMinW, look::kWindowMinH}, {look::kWindowW, look::kWindowH}, {2400, 1300}};

struct Bench {  // one page in a frame, a fake window and a fake disk
    FakeHost host;
    std::string file;                         // launcher.ini
    checks::Facts found = ExampleFacts();     // what a look finds
    runlog::State session;
    std::vector<people::Person> friends;
    std::vector<std::string> crew;
    std::vector<std::wstring> backups;
    std::wstring restored;
    int looks = 0, scripts = 0, prepared = 0, asked = 0, begun = 0, stopped = 0, over = 0, reports = 0;
    bool scriptWorks = true;
    std::unique_ptr<Desk> desk;
    std::unique_ptr<Page> page;
    Kit kit;
    PlainCanvas canvas;

    Bench() {
        Ways w;
        w.readIni = [this] { return file; };
        w.changeIni = [this](const std::function<std::string(std::string)>& f) { return file = f(file), true; };
        w.quick = [this](const std::string& ini, checks::Facts* f) {
            ++looks;
            const checks::Answer answer = f->answer;
            *f = found, f->answer = answer;
            f->mode = settings::Now(ini, Id::Mode), f->who = settings::Now(ini, Id::Who);
            f->chosen = f->chosen || !ini::Get(ini, "game_dir").value_or("").empty(), f->gameThere = f->gameThere || f->chosen;
        };
        w.script = [this](const std::string&, checks::Facts* f) {
            ++scripts;
            for (checks::Row& r : f->rows) r.ok = r.ok || (prepared && (r.id == "manifest" || r.id == "eboot_elf"));
            if (scriptWorks && f->rows.empty()) f->rows = ExampleFacts().rows;
            return scriptWorks;
        };
        w.prepare = [this](const std::string&) { return ++prepared, true; };
        w.headset = [this](const std::string&) { return ++asked, checks::Seen{checks::Answer::Found, L"Meta Quest 3", L"X 1.0", 2064, 2208}; };
        w.session = [this] { return session; };
        w.begin = [this] { return ++begun, session.any = session.on = true, session.step = L"Looking.", true; };
        w.stop = [this] { return ++stopped, true; };
        w.gameIn = [](const std::wstring& p) { return p == L"X:\\empty\\" ? std::wstring() : p.substr(0, p.size() - 1); };
        w.friends = [this](const std::string&, std::vector<people::Person>* out) { return *out = friends, true; };
        w.crew = [this](const std::string&, const std::vector<std::string>& names) {
            crew = names;
            for (people::Person& p : friends) p.crew = std::find(names.begin(), names.end(), p.name) != names.end();
            return true;
        };
        w.backups = [this] { return backups; };
        w.putBack = [this](const std::string&, const std::wstring& name) { return restored = name, true; };
        w.startOver = [this](const std::string&) { return ++over, true; };
        desk = std::make_unique<Desk>(host, w);
    }
    template <class P, class... More>
    P* Make(More... more) {
        auto made = std::make_unique<P>(host, *desk, more...);
        P* raw = made.get();
        page = std::move(made);
        page->Open();
        return raw;
    }
    bool Press(const wchar_t* name) {
        const Size window = kSizes[1];
        return kit.Press(canvas, window, name, [&](Kit& k) { page->Show(k); });
    }
    void Yes() {
        if (host.asked.empty()) return;
        const auto then = host.asked.back().then;
        host.asked.pop_back();
        if (then) then();
    }
};

// All pages with made-up values: the words on the buttons, and whether all fits.
void Looks() {
    FakeHost host;
    host.picture = true;
    Desk desk(host, {});
    desk.facts = ExampleFacts();
    ShellFrame frame;
    frame.version = L"0.0.1";
    frame.pages.push_back(std::make_unique<HomePage>(host, desk, L"A Name", L"First look"));
    frame.pages.push_back(std::make_unique<PlayPage>(host, desk));
    frame.pages.push_back(std::make_unique<PlayersPage>(host, desk));
    frame.pages.push_back(std::make_unique<VrPage>(host, desk));
    frame.pages.push_back(std::make_unique<GraphicsPage>(host, desk));
    frame.pages.push_back(std::make_unique<ControlsPage>(host, desk));
    frame.pages.push_back(std::make_unique<GuardianPage>(host, desk));
    frame.pages.push_back(std::make_unique<SystemPage>(host, desk, [] { return std::wstring(L"x"); }));
    frame.pages.push_back(std::make_unique<UpdatePage>(host));
    frame.pages.push_back(std::make_unique<ReportPage>(host, desk, [] { return report::Made{}; }));
    frame.pages.push_back(std::make_unique<HelpPage>(host));
    Kit kit;
    PlainCanvas canvas;
    int drawn = 0, most = 0;
    std::string badWord, badFit;
    for (const wchar_t* stage : {L"Ready", L"Looking", L"NoGame", L"NotPrepared", L"Preparing", L"Starting", L"Running", L"Wrong", L"NoHeadset", L"Crashed", L"Monitor"}) {
        for (const auto& page : frame.pages) {
            frame.pages[0]->Example(stage);
            frame.Go(page->Name()), frame.Settle(kit);
            for (const Size window : kSizes) {
                for (int i = 0; i < 2; ++i) kit.Run(canvas, window, Kit::Pass::Draw, {}, [&](Kit& k) { frame.Show(k, window); });
                ++drawn;
                for (const std::wstring& word : kit.buttons()) {
                    if (word.empty() || word.find(L' ') != std::wstring::npos) badWord = plain(page->Name()) + ": " + plain(word);
                }
                for (const std::wstring& text : kit.cut()) badFit = plain(page->Name()) + "." + plain(stage) + ": " + plain(text);
            }
            most = std::max(most, static_cast<int>(kit.buttons().size()));
        }
    }
    std::printf("      %d pictures, at most %d buttons on one\n", drawn, most);
    Is(badWord, "", "one word on every button");
    Is(badFit, "", "nothing is cut off, on any page, at any stage, in small and large windows");
}

void FirstTime() {
    Bench b;
    b.found = {}, b.found.looked = b.found.loader = true, b.found.drive = L"C:";
    auto* home = b.Make<HomePage>(std::wstring(L"N"), std::wstring(L"v"));
    Check(home->Quiet() && !b.Press(L"Play") && home->Now().stage == Stage::NoGame, "a new player: no Play yet");
    b.host.pick = L"X:\\empty\\", b.Press(L"Browse");
    Check(!b.host.said.empty() && b.file.empty(), "a folder without a game in it is not taken");
    b.host.pick = L"X:\\Spiele \x00FC\\D1\\", b.Press(L"Browse");
    Check(b.file == "game_dir=X:\\Spiele \xC3\xBC\\D1\r\n", "the folder is kept, whatever its letters");
    Check(b.host.Waiting() == 1 && home->Now().stage == Stage::Looking, "then the game's files are looked at, on a thread");
    b.host.Finish();
    Check(b.scripts == 1 && home->Now().stage == Stage::Ready, "and it can be played");

    Bench p;
    p.found.rows[6].ok = p.found.rows[7].ok = false;
    home = p.Make<HomePage>(std::wstring(L"N"), std::wstring(L"v"));
    Check(home->Now().stage == Stage::NotPrepared && p.Press(L"Prepare") && home->Now().stage == Stage::Preparing && !p.host.kept.empty(), "Prepare runs, and the window stays open for it");
    Check(!p.Press(L"Play") && !p.Press(L"Prepare"), "nothing else can be begun meanwhile");
    p.host.Finish();
    Check(p.prepared == 1 && p.host.kept.empty() && home->Now().stage == Stage::Ready, "afterwards it is ready");

    Bench w;
    w.found.scripted = false, w.found.rows.clear(), w.scriptWorks = false;
    home = w.Make<HomePage>(std::wstring(L"N"), std::wstring(L"v"));
    w.host.Finish();
    Check(home->Now().stage == Stage::Wrong && w.Press(L"Recheck") && w.host.Waiting() == 1, "a look that failed says so, and can be made again");
}

void Playing() {
    Bench b;
    auto* home = b.Make<HomePage>(std::wstring(L"N"), std::wstring(L"v"));
    Check(b.Press(L"Play") && b.begun == 1 && b.desk->Starting(), "Play begins a session");
    Check(!b.Press(L"Play") && home->Now().line == L"Looking.", "and only one; its step is under the button");
    b.session.running = true;
    for (int i = 0; i < 10; ++i) b.desk->Tick();
    Check(home->Now().stage == Stage::GameRunning && !b.desk->Starting(), "the game is up");
    Check(!b.Press(L"Play mode") && !b.Press(L"Resolution"), "what counts from the next start on waits for its end");
    Check(b.Press(L"VR") && b.host.went == L"VR", "the pages stay open to look at");
    Check(b.Press(L"Stop") && b.stopped == 0 && b.host.asked.size() == 1, "Stop asks first");
    b.Yes();
    Check(b.stopped == 1, "and then does it");
    b.session.on = b.session.running = false, b.session.bad = true, b.session.says = L"The game crashed after 3 minutes.";
    for (int i = 0; i < 10; ++i) b.desk->Tick();
    const Stand s = home->Now();
    Check(s.stage == Stage::Ready && !s.findings.empty() && s.findings.back().text == b.session.says && b.Press(L"Report") && b.host.went == L"Report", "it ended badly: Home says so and leads to the report");
    auto* report = b.Make<ReportPage>(std::function<report::Made()>([&b] { return ++b.reports, report::Made{true, L"X:\\r.zip", L"X:\\r", L"", {{L"report.txt", L"x", 1}}, L"x"}; }));
    Check(report->Calls() && b.Press(L"Report") && b.reports == 0, "the page calls, and makes a report when it is pressed");
    b.host.Finish();
    Check(b.reports == 1 && b.host.opened.empty() && b.Press(L"Folder") && b.host.opened == L"X:\\r", "nothing opens by itself; its folder does on a press");
    b.session.reported = true, b.desk->Look();
    Check(!report->Calls(), "then it is quiet again");
}

void Choices() {
    Bench b;
    b.Make<HomePage>(std::wstring(L"N"), std::wstring(L"v"));
    Check(b.Press(L"Play mode") && b.Press(L"Stereo") && b.file == "play.mode=stereo\r\n", "a tile on Home opens its list, and the choice is kept");
    b.Make<PlayPage>();
    Check(b.desk->Now(Id::Mode) == settings::kStereo && b.Press(L"Monitor") && b.file.empty(), "the same setting on its own page; back to the usual leaves no line");
    b.Make<GraphicsPage>();
    Check(b.Press(L"In-between pictures") && b.Press(L"Numbers") && settings::IsOn(b.file, Id::Smooth) && settings::IsOn(b.file, Id::Overlay), "switches");
    Check(b.Press(L"Default") && b.file.empty(), "Default");
    b.file = "play.mode=stereo\n", b.Make<GraphicsPage>();
    Check(!b.Press(L"Frame rate") && b.Press(L"Resolution"), "what does not count in Stereo cannot be changed there");
    b.file.clear(), b.Make<VrPage>();
    Check(!b.Press(L"Turning") && !b.Press(L"Vibration") && b.asked == 0, "VR settings wait for VR, and no headset is asked by looking");
    b.file = "play.mode=stereo\n", b.Make<VrPage>();
    Check(!b.Press(L"Step") && b.Press(L"Turning") && settings::Now(b.file, Id::Turning) == 1 && !b.Press(L"Speed") && b.Press(L"Step"), "smooth has a speed, snap has a step");
    Check(b.Press(L"Aim") && !b.Press(L"Red mark") && !b.Press(L"Shots from the muzzle") && settings::Now(b.file, Id::GunAim) == 1, "aimed with the head there is no mark, and no shot from the gun");
    Check(b.Press(L"Interface") && !b.Press(L"Its size"), "no interface, no size of it");
    const std::string before = b.file;
    Check(b.Press(L"The two eyes") == settings::kBothEyesAtOnce && (settings::kBothEyesAtOnce || b.file == before), "both eyes at once is shown, and cannot be had before it is let out");
    b.file.clear(), b.Make<VrPage>();
    Check(b.Press(L"Ask") && b.desk->facts.answer == checks::Answer::Asking, "the button asks");
    b.host.Finish();
    Check(b.asked == 1 && b.desk->facts.answer == checks::Answer::Found && b.desk->seen.width == 2064, "and hears");
    b.desk->Look();
    Check(b.desk->facts.answer == checks::Answer::Found && b.desk->facts.headset == L"Meta Quest 3", "which another look does not forget");
}

void Players() {
    Bench b;
    b.friends = {{"One", "sherpa", "Exo Titan", "", true, 3}, {"Two", "sweat", "Human Hunter", "", true, 0}, {"Three", "casual", "Awoken Warlock", "", true, 1},
                 {"Four", "grinder", "Exo Hunter", "", true, 0}, {"Five", "grinder", "Exo Hunter", "", true, 0}, {"Six", "casual", "Exo Hunter", "", false, 0}};
    b.Make<PlayersPage>();
    Check(b.host.Waiting() == 0 && !b.Press(L"Skill"), "off: nobody is asked, and nothing can be chosen for them");
    Check(b.Press(L"Everywhere") && settings::Now(b.file, Id::Who) == settings::kEverywhere, "everywhere");
    b.host.Finish();
    Check(b.desk->friends.size() == 6, "then they are asked who they are");
    b.Press(L"Six");
    Check(b.crew.empty() && !b.host.said.empty() && !b.desk->friends[5].crew, "no more than five in the crew");
    b.Press(L"Two"), b.host.Finish();
    Check(b.crew == std::vector<std::string>{"One", "Three", "Four", "Five"} && !b.desk->friends[1].crew, "one goes");
    b.Press(L"Six"), b.host.Finish();
    Check(b.crew.size() == 5 && b.crew.back() == "Six", "and another comes");
    Check(b.Press(L"Friends") && !b.Press(L"On patrol"), "with Friends no stranger is about");
    Check(b.Press(L"Chat") != settings::Of(Id::Talk).waits, "the chat waits for its merge");
    std::vector<people::Person> read;
    Check(people::Read("a warning\n{\"friends\": [{\"name\": \"A\", \"kind\": \"sweat\", \"guardian\": \"Exo Titan\", \"crew\": true, \"with_you\": 2, \"doing\": \"on, Tower\"}]}\n", &read) && read.size() == 1 && read[0].crew &&
              people::Line(read[0]) == L"Plays to win. Exo Titan. 2 times with you. Now: on, Tower.",
          "the list as their own program tells it");
    Check(!people::Read("Traceback", &read), "anything else is no list");
}

void Guardians() {
    Bench b;
    b.Make<GuardianPage>();
    Check(!b.Press(L"Restore"), "no backup: nothing to go back to");
    b.backups = {L"20261224-190311", L"20261227-203112"}, b.Make<GuardianPage>();
    Check(b.Press(L"Restore") && b.host.asked.size() == 1 && b.restored.empty(), "going back asks first");
    b.Yes(), b.host.Finish();
    Check(b.restored == L"20261227-203112", "the newest is offered");
    Check(b.Press(L"Go back to") && b.Press(L"2026-12-24 19:03") && b.Press(L"Restore"), "an older one can be picked");
    b.Yes(), b.host.Finish();
    Check(b.restored == L"20261224-190311", "and is the one");
    Check(b.Press(L"Reset") && b.over == 0, "starting over asks first");
    b.Yes(), b.host.Finish();
    Check(b.over == 1, "and then does it");
    b.session.any = b.session.on = true, b.desk->Look();
    Check(!b.Press(L"Reset") && !b.Press(L"Restore"), "never while a session is on");
}

// The table on the Controls page is the runner's own (native/README.md).
void Keys() {
    std::ifstream in(std::filesystem::path(OWN_SOURCE_DIR).parent_path() / "native" / "README.md", std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    Check(!text.empty(), "native/README.md is there");
    std::vector<std::string> rows;
    for (size_t at = 0, end; (end = text.find('\n', at)) != std::string::npos; at = end + 1) {
        if (text[at] == '|') rows.push_back(text.substr(at, end - at));
    }
    std::string wrong;
    for (const Press& p : kPresses) {
        const std::wstring keys = p.keys, pad = p.pad;
        const std::string first = plain(keys.substr(0, keys.find(L','))), button = plain(pad);
        const bool found = std::any_of(rows.begin(), rows.end(), [&](const std::string& r) {
            const std::string word = first == "left mouse button" ? "left / right mouse button" : first == "right mouse button" ? "left / right mouse button" : first;
            const std::string has = p.what == std::wstring(L"Fire") || p.what == std::wstring(L"Aim") ? "R2 / L2" : button;
            return r.find(word) != std::string::npos && r.find(has) != std::string::npos;
        });
        if (!found) wrong += first + " (" + button + ") ";
    }
    Is(wrong, "", "every line of the Controls page stands in the runner's own table");
    wrong.clear();
    for (const Touch& t : kTouches) {
        const bool found = std::any_of(rows.begin(), rows.end(), [&](std::string r) {
            r.erase(std::remove(r.begin(), r.end(), '*'), r.end());
            return r.starts_with("| " + plain(t.part) + " |") && r.find(plain(t.play)) != std::string::npos && r.find(plain(t.menus)) != std::string::npos;
        });
        if (!found) wrong += plain(t.part) + "; ";
    }
    Is(wrong, "", "and every line of the headset's controllers in its table for those");
}

// What the pages open: this project's own addresses, made of Name.cmake's, and nothing else.
void Addresses() {
    int files = 0, web = 0;
    std::string other;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(std::filesystem::path(OWN_SOURCE_DIR) / "src")) {
        if (!entry.is_regular_file()) continue;
        std::ifstream in(entry.path(), std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(in), {}};
        ++files;
        for (size_t at = 0; (at = text.find("https://", at)) != std::string::npos; ++at) {
            ++web;
            const size_t line = text.rfind('\n', at) + 1;
            const std::string before = text.substr(line, at - line);
            if (before.find("//") == std::string::npos && before.find("compare(0, 8") == std::string::npos) other = entry.path().filename().string() + ": " + text.substr(at, 60);
        }
        for (const char* net : {"WinHttp", "InternetOpen", "URLDownload", "wininet"}) {
            if (text.find(net) != std::string::npos) other = entry.path().filename().string() + ": " + net;
        }
    }
    Check(files > 25 && web > 5, "the launcher's sources were read");
    Is(other, "", "no address in them but Name.cmake's, and no code that reaches the network");
}

}  // namespace

int main() {
    Looks(), FirstTime(), Playing(), Choices(), Players(), Guardians(), Keys(), Addresses();
    return Done();
}
