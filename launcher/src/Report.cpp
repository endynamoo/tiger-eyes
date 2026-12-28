// SPDX-License-Identifier: GPL-2.0-or-later
// What goes into the zip (Report.h). Nothing here reaches the network, and nothing goes in but through Pack::Add, which cleans it first.
#include "Report.h"

#include <windows.h>

#include <shlobj.h>

#include <algorithm>
#include <cstdio>

#include "RunLog.h"
#include "Session.h"
#include "Win.h"
#include "kit/Scrub.h"
#include "kit/ZipWrite.h"
#include "name.h"

namespace app::report {
namespace {

using win::Utf8;
using win::Wide;
constexpr uint64_t kMega = 1u << 20;

// A text file: its first `head` bytes and its last `tail`, whole lines, with a line where some are left out.
bool Read(const std::wstring& path, uint64_t head, uint64_t tail, std::string* out) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    GetFileSizeEx(file, &size);
    const auto whole = static_cast<uint64_t>(size.QuadPart);
    const auto part = [file](uint64_t at, uint64_t length) {
        std::string text(static_cast<size_t>(length), '\0');
        LARGE_INTEGER to{};
        to.QuadPart = static_cast<LONGLONG>(at);
        DWORD got = 0;
        if (!SetFilePointerEx(file, to, nullptr, FILE_BEGIN) || !ReadFile(file, text.data(), static_cast<DWORD>(length), &got, nullptr)) got = 0;
        text.resize(got);
        return text;
    };
    if (whole <= head + tail) {
        *out = part(0, whole);
    } else {
        std::string first = part(0, head), last = part(whole - tail, tail);
        first.resize(first.rfind('\n') == std::string::npos ? 0 : first.rfind('\n') + 1);
        last.erase(0, last.find('\n') == std::string::npos ? last.size() : last.find('\n') + 1);
        *out = first + "[report] " + std::to_string((whole - first.size() - last.size()) / 1024) + " KB are left out here\r\n" + last;
    }
    CloseHandle(file);
    if (out->size() > 1 && (*out)[0] == '\xFF' && (*out)[1] == '\xFE') {  // PowerShell's own way of writing: the cleaner reads bytes
        *out = Utf8(std::wstring(reinterpret_cast<const wchar_t*>(out->data() + 2), (out->size() - 2) / 2));
    }
    return true;
}

// --- What is private --------------------------------------------------------------------------------------------------------------------------------

std::string Bytes(const std::wstring& text, UINT page) {
    const int n = text.empty() ? 0 : WideCharToMultiByte(page, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(page, 0, text.c_str(), static_cast<int>(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}
std::wstring Case(const std::wstring& text, DWORD how) {
    const int n = LCMapStringEx(LOCALE_NAME_INVARIANT, how, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr, 0);
    std::wstring out(static_cast<size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0) LCMapStringEx(LOCALE_NAME_INVARIANT, how, text.c_str(), static_cast<int>(text.size()), out.data(), n, nullptr, nullptr, 0);
    return out;
}
// How a text may stand in a log: as UTF-8 and in this PC's code pages, and in either case.
std::vector<std::string> Spellings(const std::wstring& text) {
    std::vector<std::string> all;
    for (const std::wstring& t : {text, Case(text, LCMAP_LOWERCASE), Case(text, LCMAP_UPPERCASE)}) {
        for (const UINT page : {static_cast<UINT>(CP_UTF8), GetACP(), GetOEMCP()}) {
            const std::string s = Bytes(t, page);
            if (!s.empty() && std::find(all.begin(), all.end(), s) == all.end()) all.push_back(s);
        }
    }
    return all;
}

scrub::Scrubber MakeScrubber(const facts::Where& where) {
    scrub::Scrubber s;
    const auto folder = [&s](std::wstring path, const char* tag) {
        if (path.empty()) return;
        for (wchar_t& c : path) c = c == L'/' ? L'\\' : c;
        wchar_t shorter[MAX_PATH]{};
        const DWORD n = GetShortPathNameW(path.c_str(), shorter, MAX_PATH);
        for (const std::string& t : Spellings(path)) s.Folder(t, tag);
        if (n && n < MAX_PATH) s.Folder(Utf8(shorter), tag);
    };
    const auto name = [&s](const std::wstring& text, const char* tag) {
        for (const std::string& t : Spellings(text)) s.Name(t, tag);
    };
    const std::wstring profile = win::NoSlash(win::KnownFolder(FOLDERID_Profile));
    folder(Wide(where.at.game), "<game>");
    folder(Wide(where.at.root), "<release>");
    folder(win::ExeDir(), "<launcher>");
    folder(win::DataDir(), "<data>");
    folder(Wide(where.at.work), "<work>");
    folder(Wide(where.at.servers), "<servers>");
    folder(Wide(where.at.bots), "<bots>");
    folder(win::KnownFolder(FOLDERID_LocalAppData), "<local>");
    folder(win::KnownFolder(FOLDERID_RoamingAppData), "<roaming>");
    folder(win::KnownFolder(FOLDERID_Documents), "<documents>");
    folder(win::KnownFolder(FOLDERID_Desktop), "<desktop>");
    folder(profile, "<profile>");
    wchar_t text[512]{};
    DWORD size = 512;
    if (GetUserNameW(text, &size)) name(text, "<user>");
    if (const size_t at = profile.find_last_of(L'\\'); at != std::wstring::npos) name(profile.substr(at + 1), "<user>");
    for (const COMPUTER_NAME_FORMAT kind : {ComputerNameNetBIOS, ComputerNameDnsHostname, ComputerNameDnsDomain}) {
        size = 512;
        if (GetComputerNameExW(kind, text, &size) && size) name(text, "<pc>");
    }
    // The addresses every session has: this PC's own, and the made-up ones of the game's private network.
    for (const char* a : {"127.0.0.1", "0.0.0.0", "10.77.0.2", "127.77.0.2", "10.77.0.1"}) s.Keep(a);
    return s;
}

struct Pack {
    zipwrite::Zip zip;
    const scrub::Scrubber& scrub;
    std::vector<Item> items;
    uint64_t bytes = 0;
    // The only way in.
    void Add(const std::string& name, const wchar_t* what, const std::string& text) {
        const std::string clean = scrub.Clean(text);
        zip.Add(name, clean);
        items.push_back({Wide(name), what, clean.size()});
        bytes += clean.size();
    }
};

// What a folder is like, without its name: a path with other letters is a reason of its own for trouble.
std::string FolderIsLike(const std::wstring& path) {
    if (path.empty()) return "none";
    const bool plain = std::all_of(path.begin(), path.end(), [](wchar_t c) { return c < 0x80; });
    return std::to_string(path.size()) + " letters" + (path.find(L' ') != std::wstring::npos ? ", with spaces" : "") + (plain ? "" : ", with letters outside A to Z") +
           (Case(path, LCMAP_LOWERCASE).find(L"onedrive") != std::wstring::npos ? ", in OneDrive" : "") +
           (path.size() > 1 && path[1] == L':' ? std::string(", on ") + static_cast<char>(towupper(path[0])) + ":" : ", not on a drive");
}

}  // namespace

bool Allowed(std::string_view path) {
    std::string p(path);
    for (char& c : p) c = c == '\\' ? '/' : scrub::Lower(c);
    for (const char* never : {"player-store", "config.json", "paths.json", "manifest", "eboot", "param.sfo", "screenshot", "frame", "capture", "secret", "token", "password", ".key", ".pem", "credential",
                              "ticket", ".pkg", ".elf", ".png", ".bmp", ".bin", "playtrace"}) {
        if (p.find(never) != std::string::npos) return false;
    }
    const std::string base = p.substr(p.rfind('/') == std::string::npos ? 0 : p.rfind('/') + 1);
    if (base.ends_with(".log") || base.ends_with(".err") || base.ends_with(".console")) return true;
    for (const char* exact : {"plan.txt", "receipt.json", "listeners.txt", "servers-stopped.txt", "boot-refused.txt", "emulator.env", "server.env", "server-environment.txt", "crash_info.txt", "d1_crash.txt"}) {
        if (base == exact) return true;
    }
    return false;
}

Made Make(const facts::Where& where, const std::wstring& run, const Lines& system) {
    Made made;
    const std::wstring data = win::DataDir();
    if (data.empty()) return made.why = L"The folder for reports was not found.", made;
    SYSTEMTIME now{};
    GetLocalTime(&now);
    const scrub::Scrubber scrubber = MakeScrubber(where);
    Pack pack{zipwrite::Zip({now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond}), scrubber, {}};

    const session::State last = session::Read();
    const runlog::Record record = runlog::Parse(win::ReadText(data + L"session.txt"));
    std::string t = std::string(OWN_NAME) + ", a player's report\r\n\r\n";
    const auto line = [&t](const std::string& name, const std::string& value) { t += name + ": " + (value.empty() ? "unknown" : value) + "\r\n"; };
    char stamp[32];
    std::snprintf(stamp, sizeof(stamp), "%04u-%02u-%02u %02u:%02u:%02u", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    line("made", stamp);
    line("last session", !last.any ? "none yet" : Utf8(last.when + L": " + (last.on ? std::wstring(L"it is on now") : last.says)));
    if (!last.note.empty()) line("note", Utf8(last.note));
    for (const char* k : {"reached", "trouble", "ran", "code", "frames a second", "headset", "players"}) {
        if (!record.Get(k).empty()) line(k, record.Get(k));
    }
    const std::string ini = facts::ReadIni();
    line("play mode", settings::Value(ini, settings::Id::Mode));
    line("AI players", settings::Value(ini, settings::Id::Who));
    line("Guardian", settings::Value(ini, settings::Id::Guardian));
    line("launcher", std::string(OWN_VERSION) + " (" + (*OWN_COMMIT ? OWN_COMMIT : "unknown") + ")");
    const std::string release = win::ReadText(Wide(where.at.root) + L"\\RELEASE.txt", kMega);
    line("release", release.empty() ? "no RELEASE.txt" : release.substr(0, release.find_first_of("\r\n")));
    for (const auto& [name, value] : system) line(Utf8(name), Utf8(value));
    line("the game's folder", FolderIsLike(Wide(where.at.game)));
    line("the launcher's folder", FolderIsLike(win::ExeDir()));
    t += "\r\nTaken out: the Windows user, this PC's name, network and e-mail addresses, private folders.\r\n"
         "Never in it: your Guardian, pictures, the game's files. It was sent by nobody but you.\r\n";
    pack.Add("report.txt", L"the summary: what was chosen, how it ended, this PC's parts", t);
    made.summary = Wide(scrubber.Clean(t));

    std::string text;
    if (Read(data + L"session.txt", kMega, 0, &text)) pack.Add("session.txt", L"how the last session went", text);
    std::vector<std::wstring> runs = win::Files(data + L"runs\\*.txt");
    for (size_t i = runs.size() > 4 ? runs.size() - 4 : 0; i < runs.size(); ++i) {
        if (runs[i] == last.name + L".txt") continue;
        if (Read(data + L"runs\\" + runs[i], kMega, 0, &text)) pack.Add("earlier/" + Utf8(runs[i]), L"how an earlier one went", text);
    }
    if (Read(data + L"launcher.log", 0, kMega, &text)) pack.Add("launcher.log", L"what the launcher did", text);
    if (Read(data + L"launcher.ini", 65536, 0, &text)) pack.Add("launcher.ini", L"your choices", text);
    if (Read(data + L"game-check.txt", kMega, 0, &text)) pack.Add("game-check.txt", L"what the check of your game said, no file of it", text);
    if (Read(data + L"session\\start.log", 0, kMega, &text)) pack.Add("start.log", L"what the start script said", text);

    // The session's own folder: the logs of the game, of the servers and of the AI players.
    bool game = false;
    const auto from = [&](const std::wstring& dir, const std::string& as) {
        for (const std::wstring& f : win::Files(dir + L"*")) {
            const std::string name = as + Utf8(f);
            if (!Allowed(name) || pack.items.size() > 60) continue;
            const bool big = f == L"emulator.log";
            const uint64_t left = 60 * kMega > pack.bytes ? 60 * kMega - pack.bytes : 0;  // what zips to less than a form takes
            if (!Read(dir + f, kMega / 2, std::min<uint64_t>(left, big ? 24 * kMega : 3 * kMega), &text) || text.empty()) continue;
            game = game || big;
            pack.Add("run/" + name, big ? L"the game's own log" : L"a log of that session", text);
        }
    };
    if (!run.empty() && win::IsFolder(run)) from(win::WithSlash(run) + L"boot\\", "boot/"), from(win::WithSlash(run), "");
    if (!game && Read(Wide(where.at.Log()), kMega / 2, 24 * kMega, &text)) pack.Add("run/shad_log.txt", L"the game's own log", text);
    for (const wchar_t* f : {L"matchbots.txt", L"brainsrun.txt"}) {
        if (Read(Wide(where.at.Bots()) + L"\\bodylab\\" + f, 0, 2 * kMega, &text)) pack.Add("players/" + Utf8(f), L"what the AI players did", text);
    }

    made.items = pack.items;
    made.folder = data + L"reports\\";
    win::MakeFolder(made.folder);
    const std::string bytes = pack.zip.Finish();
    HANDLE file = INVALID_HANDLE_VALUE;
    for (int i = 0; i < 100 && file == INVALID_HANDLE_VALUE; ++i) {  // never over another one
        if (i) Sleep(100);
        made.zip = made.folder + own::kShort + L"-report-" + win::Stamp() + L".zip";
        file = CreateFileW(made.zip.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_EXISTS) break;
    }
    DWORD written = 0;
    made.ok = file != INVALID_HANDLE_VALUE && WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) && written == bytes.size();
    const DWORD error = GetLastError();
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    if (!made.ok) {
        if (file != INVALID_HANDLE_VALUE) DeleteFileW(made.zip.c_str());
        made.why = L"The report could not be written to " + made.folder + L" (Windows error " + std::to_wstring(error) + L").";
    }
    return made;
}

}  // namespace app::report
