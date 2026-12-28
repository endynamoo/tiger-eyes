// SPDX-License-Identifier: GPL-2.0-or-later
// A session from Play to its end (src/Session.cpp), with a made-up release in a folder of its own (tests/StandIn.cpp): what it hands on, how it ends when
// the game is closed, crashes, is stopped or never comes up, that everything it started is ended and nothing stays behind, a runner put in the release's
// place and taken out again, the Guardian's backups, and a report with planted private values. No game, no real server, no headset. About 40 seconds. Run:
//   build\bin\session_selftest.exe
#include <windows.h>

#include <fstream>
#include <iterator>
#include <thread>

#include "Facts.h"
#include "Report.h"
#include "Session.h"
#include "Win.h"
#include "check.h"
#include "kit/Json.h"
#include "zip_read.h"

using namespace app;

namespace {

std::wstring g_root, g_release, g_home, g_work;

void Write(const std::wstring& path, const std::string& text) {
    win::MakeFolder(path.substr(0, path.rfind(L'\\')));
    std::ofstream(path, std::ios::binary) << text;
}
std::string Read(const std::wstring& path) { return win::ReadText(path); }
void Say(const wchar_t* name, const wchar_t* value) { SetEnvironmentVariableW(name, value); }
bool Has(const std::string& text, const std::string& what) { return text.find(what) != std::string::npos; }

int Running(const wchar_t* name) {  // of ours only
    int n = 0;
    for (const win::Running& r : win::Programs()) n += _wcsicmp(r.name.c_str(), name) == 0 && win::PathOf(r.pid).starts_with(g_release);
    return n;
}
int Left() { return Running(L"stand_game.exe") + Running(L"stand_server.exe") + Running(L"python.exe") + Running(L"pwsh.exe"); }

void Ini(const std::string& more) {
    win::WriteWhole(facts::IniPath(), "game_dir=" + win::Utf8(g_root) + "\\game\ndev.release=" + win::Utf8(g_release) + "\ndev.work=" + win::Utf8(g_work) + "\ndev.others=ignore\n" + more);
}
int Play(const std::string& more) {
    Ini(more);
    for (const wchar_t* f : {L"\\told-script.txt", L"\\told-players.txt"}) DeleteFileW((g_release + f).c_str());
    return session::Keep({});
}

}  // namespace

int main() {
    wchar_t temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temp);
    wchar_t longer[2048]{};
    GetLongPathNameW(temp, longer, 2048);
    g_root = std::wstring(longer) + L"own session test " + std::to_wstring(GetCurrentProcessId());
    g_release = g_root + L"\\release", g_home = g_root + L"\\home", g_work = g_root + L"\\work";
    win::SetHome(g_home);
    for (const wchar_t* f : {L"\\bin\\pwsh\\pwsh.exe", L"\\bin\\python\\python.exe", L"\\stand_game.exe", L"\\stand_server.exe"}) {
        win::MakeFolder((g_release + f).substr(0, (g_release + f).rfind(L'\\')));
        CopyFileW(OWN_STAND_IN, (g_release + f).c_str(), FALSE);
    }
    Write(g_release + L"\\tools\\launcher\\Start-D1Session.ps1", "x"), Write(g_release + L"\\tools\\ps4_setup\\d1-tester-setup.ps1", "x");
    Write(g_release + L"\\bin\\native\\shadPS4.exe", "the release's own runner"), Write(g_release + L"\\bin\\native\\openxr_loader.dll", "x");
    Write(g_release + L"\\bin\\python\\Lib\\site-packages\\numpy\\__init__.py", ""), Write(g_release + L"\\lab\\crucible-bots\\bodylab\\matchbots.py", "");
    for (const wchar_t* s : {L"d1-responder", L"d1-activity-host", L"shadnet-server", L"d1-oracle", L"d1-pkg"}) Write(g_release + L"\\bin\\servers\\" + s + L".exe", "x");
    Write(g_root + L"\\game\\eboot.bin", "x");
    const std::wstring store = g_work + L"\\staging\\player-store\\";
    Write(store + L"account-1.json", "mine");
    Say(L"D1_SERVERS", L"hosted"), Say(L"D1_LAUNCHER_RELAY_URL", L"wss://somewhere");  // what a shell may carry

    // --- A good session
    Check(!session::Read().any, "no session yet");
    Check(Play("players.who=all\nplayers.skill=calm\ngraphics.rate=120\n") == 0, "a session that the player closes is a good one");
    std::string told = Read(g_release + L"\\told-script.txt");
    Check(Has(told, "D1_LAUNCHER_SERVERS=this-pc\n") && Has(told, "D1_SERVERS=\n") && Has(told, "D1_LAUNCHER_RELAY_URL=\n") && Has(told, "--- settings\nD1_SERVERS=local\n") && Has(told, "D1_FPS=120\n"),
          "the start script heard: this PC, your choices, and nothing of the shell's");
    Check(Has(told, "D1_GAME=" + win::Utf8(g_root) + "\\game\n") && Has(told, "?D1_BOT_FRIENDS=") && !Has(told, "D1_STORE_DIR=${STAGING}/player-store-"), "your game, your Guardian, and the friends list");
    std::string players = Read(g_release + L"\\told-players.txt");
    Check(Has(players, "matchbots.py\nkeys\npeople\n") && Has(players, "CB_PEOPLE_MIX=sweat:0.2,casual:2.5\n") && Has(players, "D1_RUN_STAGING=" + win::Utf8(g_work) + "\\staging\n") && Has(players, "\"tower_people\": 15"),
          "the AI players' watcher ran beside it, with your choices");
    Check(Left() == 0, "nothing of it is left, though the boot left its server behind");
    session::State s = session::Read();
    Check(s.any && !s.on && !s.bad && s.says.starts_with(L"The game closed normally") && win::IsFolder(s.run), "how it ended is kept");
    Check(win::Files(g_release + L"\\tools\\launcher\\*.env").empty() && win::Files(g_home + L"\\session\\*.env").empty(), "the files for that one start are gone");
    Check(session::Backups().size() == 1 && Read(g_home + L"\\guardian-backups\\" + session::Backups()[0].name + L"\\account-1.json") == "mine", "your Guardian was backed up first");

    // --- A crash, and somebody else's Guardian
    Say(L"STANDIN_CODE", L"0xC0000005");
    Check(Play("guardian.who=geared\n") == 1, "a crash is told");
    s = session::Read();
    Check(s.bad && !s.reported && s.says.starts_with(L"The game crashed"), "and kept as one");
    Check(Has(Read(g_release + L"\\told-script.txt"), "?D1_STORE_DIR=${STAGING}/player-store-play-") && win::Exists(s.run + L"\\player-store\\account-1.json"), "the borrowed Guardian stays in that session's folder");
    Check(session::Backups().size() == 1 && !win::Exists(g_release + L"\\told-players.txt"), "yours was not touched, and nobody else played");
    Say(L"STANDIN_CODE", nullptr);

    // --- AI players that cannot come
    const std::wstring numpy = g_release + L"\\bin\\python\\Lib\\site-packages\\numpy\\__init__.py";
    DeleteFileW(numpy.c_str());
    Check(Play("players.who=all\n") == 0 && !win::Exists(g_release + L"\\told-players.txt") && !Has(Read(g_release + L"\\told-script.txt"), "D1_MM_MIN_PLAYERS"), "without their numpy the game starts alone, and the servers wait for nobody");
    Write(numpy, "");

    // --- Stop
    Say(L"STANDIN_MS", L"60000");
    int code = -1;
    std::thread keeper([&] { code = Play("play.begin=tower\n"); });
    for (int i = 0; i < 200 && !session::Read().running; ++i) Sleep(50);
    s = session::Read();
    Check(s.on && s.running && !s.step.empty() && Running(L"stand_game.exe") == 1, "while it runs the window can tell");
    Check(session::Keep({}) == 2, "there is one session at a time");
    Check(session::Stop(), "Stop finds it");
    keeper.join();
    Check(code == 0 && Left() == 0 && session::Read().says.starts_with(L"You ended the session"), "it ends, with all of its programs, and that is no fault");
    Check(!session::Stop(), "afterwards there is none to stop");
    Say(L"STANDIN_MS", nullptr);

    // --- What does not come up
    Say(L"STANDIN_REFUSE", L"1");
    Check(Play("") == 2 && session::Read().says == L"Another program uses the addresses the servers need. The System page names it.", "the start script says no: why, in plain words");
    Say(L"STANDIN_REFUSE", L"2");
    Check(Play("") == 1 && Has(win::Utf8(session::Read().says), "private network") && Left() == 0, "the boot says no after its servers were up");
    Say(L"STANDIN_REFUSE", nullptr), Say(L"STANDIN_DIE", L"1"), Say(L"STANDIN_PICTURE", L"0");
    Check(Play("") == 1 && session::Read().bad && Left() == 0, "the boot itself goes down: noticed, and nothing stays");
    Say(L"STANDIN_PICTURE", nullptr);
    Check(Play("") == 1 && session::Read().says.starts_with(L"The session broke off"), "also when the game had been up: not taken for a good end");
    Say(L"STANDIN_DIE", nullptr);

    // --- The look before it
    Ini("");
    win::WriteWhole(facts::IniPath(), Read(facts::IniPath()) + "dev.servers=" + win::Utf8(g_root) + "\\none\n");
    Check(session::Keep({}) == 2 && session::Read().says.starts_with(L"Missing: "), "a missing server: nothing is started");
    Say(L"STANDIN_ROW", L"manifest"), DeleteFileW((g_home + L"\\game-check.txt").c_str());
    Check(Play("") == 2 && !win::Exists(g_release + L"\\told-script.txt"), "a game that is not prepared: nothing is started");
    Check(facts::Prepare(facts::FromIni(facts::ReadIni())) && Play("") == 0, "Prepare, and then it does");
    Say(L"STANDIN_ROW", nullptr);
    Check(session::Keep({false, true}) == 0 && Has(Read(g_release + L"\\told-script.txt"), "-DryRun\n"), "a dry run asks the start script the same");
    Check(win::Files(g_release + L"\\tools\\launcher\\*.env").empty() && Left() == 0, "and leaves nothing");

    // --- Another runner in the release's place
    const std::wstring native = g_release + L"\\bin\\native\\";
    Write(g_root + L"\\mine\\d1native.exe", "a runner of my own");
    Check(Play("dev.runner=" + win::Utf8(g_root) + "\\mine\\d1native.exe\n") == 0 && Has(Read(g_release + L"\\told-script.txt"), "--- runner\na runner of my own\n"), "dev.runner plays");
    Check(Read(native + L"shadPS4.exe") == "the release's own runner" && !win::Exists(native + L"shadPS4.exe.release"), "and the release's own is back");
    MoveFileExW((native + L"shadPS4.exe").c_str(), (native + L"shadPS4.exe.release").c_str(), 0), Write(native + L"shadPS4.exe", "left over");
    Check(Play("") == 0 && Has(Read(g_release + L"\\told-script.txt"), "--- runner\nthe release's own runner\n"), "what a session that was cut off left is put right first");

    // --- The Guardian
    const facts::Where where = facts::FromIni(facts::ReadIni());
    Write(store + L"account-1.json", "later");
    const std::wstring first = session::Backups()[0].name;
    Check(session::PutBack(where, first) && Read(store + L"account-1.json") == "mine", "back to an earlier Guardian");
    Check(Read(g_home + L"\\guardian-backups\\" + session::Backups().back().name + L"\\account-1.json") == "later", "and the present one is in the backups now");
    Check(!session::PutBack(where, L"..\\home") && !session::PutBack(where, L"none"), "only one of the backups");
    Check(session::StartOver(where) && !win::Exists(store + L"account-1.json") && Read(g_home + L"\\guardian-backups\\" + session::Backups().back().name + L"\\account-1.json") == "mine", "start over: yours goes to the backups");
    const std::vector<std::wstring> many = session::ToPrune({L"a", L"b", L"c", L"d", L"e"}, 2);
    Check(many == std::vector<std::wstring>{L"b", L"c"} && session::ToPrune({L"a", L"b"}, 2).empty(), "of many backups the first and the newest stay");

    // --- The report
    Say(L"STANDIN_CODE", L"3");
    Play("");
    Say(L"STANDIN_CODE", nullptr);
    s = session::Read();
    wchar_t user[256]{}, pc[256]{};
    DWORD n = 256, m = 256;
    GetUserNameW(user, &n), GetComputerNameW(pc, &m);
    Write(s.run + L"\\boot\\d1-responder.log", "user " + win::Utf8(user) + " on " + win::Utf8(pc) + "x at 203.0.113.77, mail a.person@example.org, X:\\Private\\place\\y\n127.77.0.2 up\n");
    Write(s.run + L"\\boot\\frame-0001.png", "picture"), Write(s.run + L"\\boot\\ticket-1.log", "secret"), Write(s.run + L"\\player-store\\account-1.json", "save");
    const report::Made made = report::Make(where, s.run, {{L"Graphics card", L"A card"}});
    Check(made.ok && win::Exists(made.zip), "a report is made");
    Check(session::Read().reported, "and that is known");
    std::map<std::string, std::string> zip;
    {
        std::ifstream in(made.zip, std::ios::binary);
        const std::string bytes{std::istreambuf_iterator<char>(in), {}};
        zip = ziptest::Unzip(bytes);
    }
    Check(zip.count("report.txt") && zip.count("session.txt") && zip.count("launcher.log") && zip.count("run/boot/emulator.log") && zip.count("run/boot/d1-responder.log") && zip.count("run/plan.txt"), "with what tells how it went");
    std::string whole;
    bool wrong = false;
    for (const auto& [name, text] : zip) whole += name + "\n" + text + "\n", wrong = wrong || Has(name, "png") || Has(name, "ticket") || Has(name, "store") || Has(name, "eboot");
    Check(!wrong, "no picture, no ticket, no save, nothing of the game");
    const std::string log = zip["run/boot/d1-responder.log"];
    Check(!Has(log, "203.0.113.77") && !Has(log, "a.person") && !Has(log, "Private") && Has(log, "127.77.0.2 up"), "planted values are out, the servers' own address stays");
    bool clean = !Has(whole, win::Utf8(g_root));
    if (wcslen(user) > 4) clean = clean && !Has(whole, win::Utf8(user));
    if (wcslen(pc) > 4) clean = clean && !Has(whole, win::Utf8(pc));
    Check(clean, "nowhere in it the user's name, this PC's, or a folder of theirs");
    Check(Has(zip["report.txt"], "The game crashed") || Has(zip["report.txt"], "The game ended"), "its first page says how the session ended");

    // --- The program itself, as the window starts it
    Ini("");
    win::Job job;
    HANDLE out = win::OutFile(g_root + L"\\out.txt");
    win::Child child = win::Start({win::Utf8(OWN_LAUNCHER), "--home", win::Utf8(g_home), "--start"}, win::Environment(), g_root, job, out);
    CloseHandle(out);
    Check(child.Done(60000) && child.Code() == 0 && Has(Read(g_root + L"\\out.txt"), "The game closed normally"), "--start in a terminal says each step and ends with the game");
    child.Close();
    const win::Said odd = win::Ask({win::Utf8(OWN_LAUNCHER), "--home", win::Utf8(g_home), "--sart"}, win::Environment(), g_root, 20000);
    Check(odd.code == 2 && Has(odd.text, "There is no word"), "a word that is none is told, and nothing is started");

    // The keeper is ended from outside: all it started ends with it, and the next look says what happened.
    Say(L"STANDIN_MS", L"60000");
    {
        win::Job other;
        win::Child cut = win::Start({win::Utf8(OWN_LAUNCHER), "--home", win::Utf8(g_home), "--start"}, win::Environment(), g_root, other);
        for (int i = 0; i < 300 && !session::Read().running; ++i) Sleep(50);
        TerminateProcess(cut.process, 9), cut.Close();
        for (int i = 0; i < 100 && Left(); ++i) Sleep(50);
        Check(Left() == 0 && session::Read().bad && !session::Read().on, "the keeper is killed: its session is gone with it, and that is told");
    }
    Say(L"STANDIN_MS", nullptr);

    SetCurrentDirectoryW(temp);
    for (int i = 0; i < 40 && win::IsFolder(g_root); ++i) win::DeleteTree(g_root), Sleep(50);
    Check(!win::IsFolder(g_root), "the test's folder is gone");
    return Done();
}
