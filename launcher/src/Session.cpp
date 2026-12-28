// SPDX-License-Identifier: GPL-2.0-or-later
#include "Session.h"

#include <windows.h>

#include <algorithm>
#include <memory>

#include "Headset.h"
#include "Win.h"
#include "kit/Json.h"
#include "name.h"

namespace app::session {
namespace {

using runlog::End;
using win::Utf8;
using win::Wide;

std::wstring StatePath() { return win::DataDir() + L"session.txt"; }
std::wstring RunsDir() { return win::DataDir() + L"runs\\"; }

// One name for each launcher's folder: a test with a folder of its own never meets the player's.
std::wstring Known(const wchar_t* what) {
    uint64_t hash = 1469598103934665603ull;
    for (const wchar_t c : win::DataDir()) hash = (hash ^ static_cast<uint64_t>(towlower(c))) * 1099511628211ull;
    return std::wstring(L"Local\\") + own::kShort + L"-" + what + L"-" + std::to_wstring(hash);
}

bool Alive(const runlog::Record& r) {
    const DWORD pid = std::strtoul(r.Get("keeper").c_str(), nullptr, 10);
    HANDLE process = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid) : nullptr;
    if (!process) return false;
    const bool same = std::to_string(win::BornAt(process)) == r.Get("born") && WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    CloseHandle(process);
    return same;
}

constexpr const wchar_t* kLeftOver = L".play-";  // the profiles we lay beside the release's own

}  // namespace

// --- What the window reads --------------------------------------------------------------------------------------------------------------------------

State Read() {
    State s;
    const runlog::Record r = runlog::Parse(win::ReadText(StatePath(), 1u << 20));
    if (r.values.empty()) return s;
    s.any = true;
    const std::string stage = r.Get("stage");
    s.on = stage != "ended" && Alive(r);
    s.running = s.on && stage == "running";
    s.step = Wide(r.Get("step")), s.when = Wide(r.Get("started")), s.name = Wide(r.Get("name")), s.run = Wide(r.Get("run"));
    s.says = Wide(r.Get("says")), s.note = Wide(r.Get("note"));
    if (!s.on && stage != "ended") {
        s.bad = true, s.says = runlog::Says(End::Lost, {}, {});
    } else {
        s.bad = r.Get("bad") == "yes";
    }
    const std::vector<std::wstring> reports = win::Files(win::DataDir() + L"reports\\*.zip");
    for (const std::wstring& zip : reports) {  // "...-20261227-203112.zip": made after this one began
        if (zip.size() > 19 && s.name.size() >= 15 && zip.substr(zip.size() - 19, 15) > s.name.substr(s.name.size() - 15)) s.reported = true;
    }
    return s;
}

bool Begin() {
    std::wstring line = L"\"" + win::ExePath() + L"\" --start --from-window";
    if (win::HomeSet()) line += L" --home \"" + win::NoSlash(win::DataDir()) + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(win::ExePath().c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, win::ExeDir().c_str(), &si, &pi)) {
        win::Log("play: the keeper could not be started (Windows error %lu)", GetLastError());
        return false;
    }
    WaitForSingleObject(pi.hProcess, 300);  // so that its first word is there when the window looks
    CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    return true;
}

bool Stop() {
    HANDLE stop = OpenEventW(EVENT_MODIFY_STATE, FALSE, Known(L"stop").c_str());
    if (!stop) return false;
    const bool ok = SetEvent(stop) != 0;
    CloseHandle(stop);
    return ok;
}

// --- The Guardian --------------------------------------------------------------------------------------------------------------------------------------

static std::wstring BackupsDir() { return win::DataDir() + L"guardian-backups\\"; }

std::vector<Backup> Backups() {
    std::vector<Backup> out;
    for (const std::wstring& name : win::Folders(BackupsDir())) out.push_back({name});
    return out;
}
std::vector<std::wstring> ToPrune(std::vector<std::wstring> names, size_t keep) {
    std::sort(names.begin(), names.end());
    if (names.size() <= keep + 1) return {};
    return {names.begin() + 1, names.end() - static_cast<ptrdiff_t>(keep)};
}
static std::wstring FreeName() {
    std::wstring name = win::Stamp();
    for (int i = 2; win::Exists(BackupsDir() + name); ++i) name = win::Stamp() + L"-" + std::to_wstring(i);
    return name;
}
bool BackUp(const facts::Where& where) {
    const std::wstring store = facts::StoreDir(where);
    if (!win::IsFolder(store) || win::Files(store + L"*").empty()) return true;
    win::MakeFolder(BackupsDir());
    const std::wstring to = BackupsDir() + FreeName();
    if (!win::CopyTree(store, to)) {
        win::Log("guardian: could not be backed up to %s (Windows error %lu)", Utf8(to).c_str(), GetLastError());
        win::DeleteTree(to);
        return false;
    }
    for (const std::wstring& old : ToPrune(win::Folders(BackupsDir()), 10)) win::DeleteTree(BackupsDir() + old);
    return true;
}
bool StartOver(const facts::Where& where) {
    const std::wstring store = facts::StoreDir(where);
    if (!win::IsFolder(store)) return true;
    win::MakeFolder(BackupsDir());
    const std::wstring to = BackupsDir() + FreeName();
    if (MoveFileExW(win::NoSlash(store).c_str(), to.c_str(), 0)) return true;
    if (!win::CopyTree(store, to)) {  // on another drive
        win::DeleteTree(to);
        return false;
    }
    win::DeleteTree(store);
    return true;
}
bool PutBack(const facts::Where& where, const std::wstring& name) {
    const std::wstring from = BackupsDir() + name, store = facts::StoreDir(where), aside = win::NoSlash(store) + L".new";
    if (name.empty() || name.find_first_of(L"\\/.") != std::wstring::npos || !win::IsFolder(from)) return false;
    win::DeleteTree(aside);
    win::MakeFolder(win::NoSlash(store).substr(0, win::NoSlash(store).find_last_of(L'\\')));
    if (!win::CopyTree(from, aside) || !StartOver(where)) return false;  // whole first, then the present one goes to the backups
    return MoveFileExW(aside.c_str(), win::NoSlash(store).c_str(), 0) != 0;
}

// --- A runner in the place of the release's own ------------------------------------------------------------------------------------------------------------

static constexpr const wchar_t *kExe = L"\\shadPS4.exe", *kKept = L"\\shadPS4.exe.release";

Borrowed::Borrowed(const facts::Where& where) : native_(Wide(where.at.Native())), runner_(where.runner), loader_(where.Loader()) {}
bool Borrowed::Restore(const std::wstring& native) {
    if (!win::Exists(native + kKept)) return true;
    for (int i = 0; i < 40; ++i) {  // Windows holds a program's file for a moment after it has ended
        if (MoveFileExW((native + kKept).c_str(), (native + kExe).c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
        Sleep(250);
    }
    return false;
}
bool Borrowed::Put(std::wstring* why) {
    if (!Restore(native_)) return *why = L"The runner of an earlier session is still in use. Wait a few seconds, then try again.", false;
    if (runner_.empty()) return true;
    if (!MoveFileExW((native_ + kExe).c_str(), (native_ + kKept).c_str(), 0) || (put_ = true, !CopyFileW(runner_.c_str(), (native_ + kExe).c_str(), FALSE))) {
        return *why = L"The runner of dev.runner could not be put in its place.", Return(), false;
    }
    const std::wstring there = native_ + L"\\openxr_loader.dll";
    if (win::Exists(loader_) && !win::Exists(there)) putLoader_ = CopyFileW(loader_.c_str(), there.c_str(), TRUE) != 0;
    return true;
}
void Borrowed::Return() {
    if (put_ && !Restore(native_)) win::Log("start: the release's own runner could not be put back yet; the next start does it");
    if (putLoader_) DeleteFileW((native_ + L"\\openxr_loader.dll").c_str());
    put_ = putLoader_ = false;
}

// --- The keeper ----------------------------------------------------------------------------------------------------------------------------------------------

namespace {

// What it writes for the window, and prints for a terminal.
class Diary {
public:
    Diary(std::wstring name, bool write) : write_(write), name_(std::move(name)) {
        r_.Set("keeper", std::to_string(GetCurrentProcessId()));
        r_.Set("born", std::to_string(win::BornAt(GetCurrentProcess())));
        r_.Set("name", Utf8(name_));
        SYSTEMTIME t{};
        GetLocalTime(&t);
        char text[32];
        std::snprintf(text, sizeof(text), "%04u-%02u-%02u %02u:%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute);
        r_.Set("started", text);
        r_.Set("launcher", std::string(OWN_VERSION) + " " + OWN_COMMIT);
        r_.Set("stage", "starting");
    }
    void Step(const std::wstring& text) {
        if (text == step_) return;
        step_ = text;
        win::Log("session: %s", Utf8(text).c_str());
        win::Print(text);
        r_.Set("step", Utf8(text));
        Write();
    }
    void Set(const char* name, const std::string& value) { r_.Set(name, value); }
    void Write() {
        if (write_) win::WriteWhole(StatePath(), r_.Text());
    }
    void End(End how, const std::wstring& says, const std::wstring& note) {
        r_.Set("stage", "ended"), r_.Set("end", runlog::Name(how)), r_.Set("says", Utf8(says)), r_.Set("note", Utf8(note));
        r_.Set("bad", runlog::Bad(how) ? "yes" : "no");
        win::Log("session: ended: %s: %s", runlog::Name(how), Utf8(says).c_str());
        win::Print(says);
        if (!note.empty()) win::Print(note);
        Write();
        if (!write_) return;
        win::MakeFolder(RunsDir());
        win::WriteWhole(RunsDir() + name_ + L".txt", r_.Text());
        std::vector<std::wstring> runs = win::Files(RunsDir() + L"*.txt");
        for (size_t i = 0; runs.size() > 20 && i < runs.size() - 20; ++i) DeleteFileW((RunsDir() + runs[i]).c_str());
    }

private:
    bool write_;
    std::wstring name_, step_;
    runlog::Record r_;
};

// The game's log as it grows. The start removes the old one, so a file from before the start is none.
class Tail {
public:
    Tail(std::wstring path, uint64_t since) : path_(std::move(path)), since_(since) {}
    void Read(runlog::Reader* to) {
        HANDLE file = CreateFileW(path_.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE) return;
        FILETIME written{};
        LARGE_INTEGER size{};
        GetFileSizeEx(file, &size);
        const bool ours = GetFileTime(file, nullptr, nullptr, &written) && (static_cast<uint64_t>(written.dwHighDateTime) << 32 | written.dwLowDateTime) >= since_;
        if (ours) {
            if (size.QuadPart < at_) at_ = 0;
            LARGE_INTEGER from{};
            from.QuadPart = at_;
            SetFilePointerEx(file, from, nullptr, FILE_BEGIN);
            std::string piece(1u << 16, '\0');
            for (int i = 0; i < 256; ++i) {  // at most 16 MB a time
                DWORD got = 0;
                if (!ReadFile(file, piece.data(), static_cast<DWORD>(piece.size()), &got, nullptr) || !got) break;
                to->Take(std::string_view(piece.data(), got));
                at_ += got;
            }
        }
        CloseHandle(file);
    }

private:
    std::wstring path_;
    uint64_t since_;
    long long at_ = 0;
};

// The start script's receipt, once the run is over.
bool Receipt(const std::wstring& boot, runlog::Facts* f) {
    std::string text = win::ReadText(boot + L"\\receipt.json");
    if (text.starts_with("\xEF\xBB\xBF")) text.erase(0, 3);
    json::Value v;
    std::string error;
    if (text.empty() || !json::Parse(text, &v, &error) || !v["endedUtc"].IsString()) return false;
    f->ended = true;
    if (v["emulatorExitedByItself"].IsTrue() && v["emulatorExitCode"].type == json::Value::Type::Number) {
        f->haveCode = true, f->code = static_cast<uint32_t>(std::strtoll(v["emulatorExitCode"].text.c_str(), nullptr, 10));
    }
    if (v["refused"].IsArray() && !v["refused"].items.empty()) f->refusal = v["refused"].items[0].text;
    return true;
}

std::string Tail2(const std::string& text, size_t most) { return text.size() > most ? text.substr(text.size() - most) : text; }

std::wstring RunFolder(const std::string& said) {  // "run folder: <path> (manifest.json, ..."
    const size_t at = said.rfind("run folder: ");
    if (at == std::string::npos) return {};
    const size_t end = said.find(" (manifest.json", at);
    return end == std::string::npos ? std::wstring() : Wide(said.substr(at + 12, end - at - 12));
}

// The boot, the script that keeps the servers and the game: "contained boot started (pid 1234): ...". Only if it is one of ours.
win::Child BootOf(const std::string& said, const win::Job& job) {
    win::Child boot;
    const size_t at = said.rfind("contained boot started (pid ");
    if (at == std::string::npos) return boot;
    boot.pid = std::strtoul(said.c_str() + at + 28, nullptr, 10);
    boot.process = boot.pid ? OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, boot.pid) : nullptr;
    BOOL ours = FALSE;
    if (boot.process && (!IsProcessInJob(boot.process, job.handle(), &ours) || !ours)) boot.Close();
    return boot;
}

struct TakeAway {  // files that are there for one start only
    std::vector<std::wstring> files;
    ~TakeAway() {
        for (const std::wstring& f : files) DeleteFileW(f.c_str());
    }
};

FILETIME Now() {
    FILETIME t{};
    GetSystemTimeAsFileTime(&t);
    return t;
}

}  // namespace

int Keep(const Options& options) {
    win::OpenOutput();
    if (win::DataDir().empty()) return win::Print(L"Windows does not tell where the launcher's folder is."), 2;
    // One session at a time, and only for as long as this program lives.
    HANDLE one = CreateMutexW(nullptr, TRUE, Known(L"session").c_str());
    const bool taken = !one || GetLastError() == ERROR_ALREADY_EXISTS;
    std::unique_ptr<void, decltype(&CloseHandle)> held(one, &CloseHandle);
    if (taken && !options.dryRun) return win::Print(L"A session is on already."), 2;

    const std::string ini = facts::ReadIni();
    const facts::Where where = facts::FromIni(ini);
    const std::wstring name = L"play-" + win::Stamp();
    const std::string run = Utf8(name);
    const int mode = settings::Now(ini, settings::Id::Mode), who = settings::Now(ini, settings::Id::Who), whose = settings::Now(ini, settings::Id::Guardian);
    Diary diary(name, !options.dryRun);
    HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, options.dryRun ? nullptr : Known(L"stop").c_str());
    std::unique_ptr<void, decltype(&CloseHandle)> stopHeld(stop, &CloseHandle);
    const auto stopped = [&](DWORD ms = 0) { return WaitForSingleObject(stop, ms) == WAIT_OBJECT_0; };
    const auto refuse = [&](const std::wstring& why) {
        diary.End(End::Refused, why, {});
        return 2;
    };
    win::Log("session: %s %s, %s, %s, AI players %s, Guardian %s", run.c_str(), OWN_VERSION, options.dryRun ? "dry run" : options.window ? "from the window" : "from a terminal",
             settings::Value(ini, settings::Id::Mode), settings::Value(ini, settings::Id::Who), settings::Value(ini, settings::Id::Guardian));

    // --- First the look
    diary.Step(L"Looking.");
    checks::Facts f;
    facts::Quick(where, ini, &f);
    if (f.chosen && f.gameThere && f.missing.empty()) {
        const bool good = f.scripted && std::none_of(f.rows.begin(), f.rows.end(), [](const checks::Row& r) { return !r.ok; });
        if (!good) diary.Step(L"Looking at your game."), facts::Script(where, &f, stop);
    }
    if (stopped()) return diary.End(End::Stopped, L"You stopped the start.", {}), 2;
    const std::vector<checks::Check> checks = checks::Checks(f);
    if (options.dryRun) {
        for (const checks::Check& c : checks) {
            static constexpr const wchar_t* kWord[] = {L"ok    ", L"wait  ", L"note  ", L"STOP  "};
            win::Print(kWord[static_cast<int>(c.degree)] + c.name + L": " + c.line);
        }
    }
    if (const checks::Check* bad = checks::FirstStop(checks)) return refuse(bad->line);
    if (!f.scripted) return refuse(L"Your game could not be looked at. The log says more.");
    if (mode != settings::kMonitor && !options.dryRun) {
        diary.Step(L"Asking for your headset.");
        const headset::Seen seen = headset::Ask(where.Loader(), 25000, stop);
        if (stopped()) return diary.End(End::Stopped, L"You stopped the start.", {}), 2;
        switch (seen.answer) {
            case checks::Answer::NoHeadset: return refuse(L"No headset is connected. Connect it, then press Play. Or choose Monitor as your play mode.");
            case checks::Answer::NoRuntime: return refuse(f.runtime.name + L" does not run. Start it and connect your headset, then press Play.");
            case checks::Answer::Silent: return refuse(f.runtime.name + L" did not answer. Start it and connect your headset, then press Play.");
            default: break;
        }
        diary.Set("headset", Utf8(seen.name + (seen.software.empty() ? L"" : L" (" + seen.software + L")")));
    }

    // --- Then what this start is
    const std::wstring ours = win::DataDir() + L"session\\";
    const std::wstring settingsFile = ours + name + L".env", choicesFile = ours + L"players.json", profileFile = Wide(plan::ProfileFile(where.at, run));
    const plan::Pairs knobs = plan::Settings(ini, plan::OwnLines(ini), facts::CardMemory());
    const plan::Pairs env = plan::Environment(win::Environment(), where.at, Utf8(profileFile));
    // Without what the AI players need, the servers are not told of any: a match would begin with nobody in it.
    const bool canCome = f.bots && f.python && f.numpy;
    const std::string profile = plan::Profile(canCome ? ini : settings::Choose(ini, settings::Id::Who, settings::kNobody), run, !where.at.work.empty());
    const plan::Words words = plan::StartWords(where.at, ini, run, Utf8(settingsFile), options.dryRun);
    if (const std::string wrong = plan::Check(knobs, env); !wrong.empty()) return win::Log("session: refused: %s", wrong.c_str()), refuse(L"This start would leave this PC, so it is not made. The log says why.");
    if (options.dryRun) {
        win::Print(L"\r\nThe settings it hands on:\r\n" + Wide(plan::Lines(knobs)) + L"\r\nThe profile over the session's own:\r\n" + Wide(profile));
        if (who) win::Print(L"The AI players' choices:\r\n" + Wide(plan::BotsChoices(ini)));
    }

    win::MakeFolder(ours);
    if (!options.dryRun && whose == settings::kOwn) {
        diary.Step(L"Backing up your Guardian.");
        if (!BackUp(where)) return refuse(L"Your Guardian could not be backed up, so nothing was started. The log says more.");
    }
    TakeAway away;
    const std::wstring profiles = Wide(where.at.root) + L"\\tools\\launcher\\";
    if (!options.dryRun) {  // of a session that was cut off
        for (const std::wstring& old : win::Files(profiles + kLeftOver + L"*-guardian.env")) DeleteFileW((profiles + old).c_str());
    }
    away.files = {settingsFile, profileFile};
    if (!win::WriteWhole(settingsFile, plan::Lines(knobs)) || !win::WriteWhole(profileFile, profile) || !win::WriteWhole(choicesFile, plan::BotsChoices(ini)))
        return refuse(L"The settings for this session could not be written. Is the folder of the release one you can write to?");

    if (options.dryRun) {
        win::Print(L"The release's own start script says:");
        const win::Said said = win::Ask(words, env, Wide(where.at.root), 5 * 60 * 1000);
        win::Print(Wide(said.text));
        const bool ready = said.done && said.code == 0 && said.text.find("NOT READY") == std::string::npos;
        win::Print(ready ? L"Dry run: ready. Nothing was started." : L"Dry run: NOT ready. Nothing was started.");
        return ready ? 0 : 2;
    }

    // --- And now it is made
    Borrowed borrowed(where);
    std::wstring why;
    if (!borrowed.Put(&why)) return refuse(why);
    diary.Step(L"Starting the servers on this PC.");
    const FILETIME began = Now();
    const uint64_t since = static_cast<uint64_t>(began.dwHighDateTime) << 32 | began.dwLowDateTime;
    const ULONGLONG clock = GetTickCount64();
    const std::wstring startLog = ours + L"start.log";
    HANDLE out = win::OutFile(startLog);
    win::Job game, players;
    win::Child script = win::Start(words, env, Wide(where.at.root), game, out);
    if (out) CloseHandle(out);
    if (!script) return refuse(L"The release's start script could not be started. The log says more.");
    while (!script.Done(200) && !stopped()) {
    }
    runlog::Facts facts;
    runlog::Reader log;
    std::string said = win::ReadText(startLog);
    if (!script.Done()) {
        game.End(), script.Close();
        return diary.End(End::Stopped, L"You stopped the start.", {}), 2;
    }
    const DWORD code = script.Code();
    script.Close();
    std::wstring runDir = RunFolder(said);
    if (code || runDir.empty()) {
        game.End();
        win::Log("session: the start script ended with %lu: %s", code, Tail2(said, 1600).c_str());
        diary.Set("run", Utf8(runDir));
        return refuse(runlog::WhyNot(said));
    }
    diary.Set("run", Utf8(runDir));
    const std::wstring boot = runDir + L"\\boot";
    win::Child keeper = BootOf(said, game);
    facts.started = true;

    win::Child watcher;
    if (who && canCome) {
        const std::wstring staging = runDir.substr(0, runDir.rfind(L"\\full-game\\"));
        HANDLE told = win::OutFile(runDir + L"\\bots.log");
        watcher = win::Start(plan::BotsWords(where.at), plan::BotsEnvironment(env, where.at, ini, Utf8(staging), Utf8(choicesFile)), Wide(where.at.Bots()) + L"\\bodylab", players, told, true);
        if (told) CloseHandle(told);
        diary.Set("players", watcher ? "on" : "could not be started");
    } else if (who) {
        diary.Set("players", "missing");
    }
    diary.Step(L"Starting the game.");

    Tail tail(Wide(where.at.Log()), since);
    ULONGLONG askedAt = 0, goneAt = 0;
    int shown = -1;
    bool running = false;
    for (;;) {
        const bool now = stopped(400);
        tail.Read(&log);
        if (log.last != shown && log.last >= 0) {
            shown = log.last;
            const wchar_t* text = L"";
            for (const runlog::Mark& m : runlog::kMarks) {
                if (m.what == log.last) text = m.now;
            }
            if (!running && log.reached[runlog::kPicture]) running = true, diary.Set("stage", "running");
            diary.Step(text);
        }
        if (now && !askedAt) {
            facts.asked = true, askedAt = GetTickCount64();
            diary.Step(L"Ending the session.");
            HANDLE file = CreateFileW((boot + L"\\stop").c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, 0, nullptr);
            if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        }
        if (Receipt(boot, &facts)) break;
        if (const std::string no = win::ReadText(runDir + L"\\boot-refused.txt"); !no.empty()) {
            facts.refusal = no;
            break;
        }
        if (askedAt && GetTickCount64() - askedAt > 60000) break;
        // The boot has gone, or everything has, and nobody wrote an end: what it kept has nobody left to end it but us.
        if (keeper ? !keeper.Done() : game.Alive() > 0) goneAt = 0;
        else if (!goneAt) goneAt = GetTickCount64();
        else if (GetTickCount64() - goneAt > 3000) break;
    }
    const bool alone = keeper && keeper.Done();
    facts.ranMs = GetTickCount64() - clock;
    if (watcher) players.End(), watcher.Close();
    // The start script ends the servers and gathers its logs by itself; whatever is left after that is ended here.
    diary.Step(L"Ending the servers.");
    for (const ULONGLONG until = GetTickCount64() + (alone ? 0 : 30000); game.Alive() && !(keeper && keeper.Done()) && GetTickCount64() < until;) Sleep(200);
    for (int i = 0; i < 10 && game.Alive(); ++i) Sleep(100);
    keeper.Close();
    if (game.Alive()) win::Log("session: %d program(s) of it were still there and are ended now", game.Alive()), game.End();
    tail.Read(&log), log.End();
    if (const std::string no = win::ReadText(runDir + L"\\boot-refused.txt"); !no.empty()) facts.refusal = no;  // it says more than the receipt
    borrowed.Return();
    if (whose != settings::kOwn) {  // made for this session: it stays in its folder
        const std::wstring made = runDir.substr(0, runDir.rfind(L"\\full-game\\")) + L"\\player-store-" + name;
        if (win::IsFolder(made)) MoveFileExW(made.c_str(), (runDir + L"\\player-store").c_str(), 0);
    }

    const End how = runlog::Judge(facts, log);
    diary.Set("ran", std::to_string(facts.ranMs / 1000) + " s");
    if (facts.haveCode) diary.Set("code", std::to_string(facts.code));
    if (log.readings) {
        char text[64];
        std::snprintf(text, sizeof(text), "%.1f on average, %.1f at the lowest", log.Average(), log.slowest);
        diary.Set("frames a second", text);
    }
    std::string reached, trouble;
    for (const runlog::Mark& m : runlog::kMarks) {
        if (log.reached[m.what]) reached += (reached.empty() ? "" : ", ") + std::string(m.name);
    }
    for (const int t : log.trouble) trouble += (trouble.empty() ? "" : ", ") + std::string(runlog::kTroubles[t].name);
    diary.Set("reached", reached.empty() ? "nothing" : reached), diary.Set("trouble", trouble.empty() ? "none" : trouble);
    diary.End(how, runlog::Says(how, facts, log), runlog::Note(log, mode));
    if (runlog::Bad(how) && options.window) {  // the window, or a new one, comes to its Report page
        std::wstring line = L"\"" + win::ExePath() + L"\" --page Report";
        if (win::HomeSet()) line += L" --home \"" + win::NoSlash(win::DataDir()) + L"\"";
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(win::ExePath().c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, win::ExeDir().c_str(), &si, &pi)) CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    }
    return runlog::Bad(how) ? 1 : 0;
}

}  // namespace app::session
