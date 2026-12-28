// SPDX-License-Identifier: GPL-2.0-or-later
#include "Facts.h"

// clang-format off
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
// clang-format on
#include <shlobj.h>

#include <algorithm>
#include <cwchar>
#include <vector>

#include "RunLog.h"
#include "Win.h"

namespace app::facts {
namespace {

using win::Exists;
using win::Wide;

std::string Line(std::string_view ini, const char* key) { return win::Utf8(win::NoSlash(Wide(ini::Get(ini, key).value_or("")))); }

std::wstring RegText(HKEY root, const std::wstring& key, const wchar_t* value) {
    wchar_t text[1024]{};
    DWORD bytes = sizeof(text);
    if (RegGetValueW(root, key.c_str(), value, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, text, &bytes) != ERROR_SUCCESS) return {};
    return text;
}
uint64_t RegNumber(HKEY root, const std::wstring& key, const wchar_t* value) {
    unsigned char raw[8]{};  // the card's memory is a QWORD, a DWORD or bare bytes, as its driver likes
    DWORD bytes = sizeof(raw), type = 0;
    if (RegGetValueW(root, key.c_str(), value, RRF_RT_REG_QWORD | RRF_RT_REG_DWORD | RRF_RT_REG_BINARY, &type, raw, &bytes) != ERROR_SUCCESS) return 0;
    uint64_t n = 0;
    for (DWORD i = bytes; i > 0; --i) n = n << 8 | raw[i - 1];
    return n;
}

bool SameName(const std::wstring& a, const wchar_t* b) { return _wcsicmp(a.c_str(), b) == 0; }

// Which of the servers' ports somebody listens on, where it would be in the way: this PC's own address, the servers' one, or all of them.
std::vector<checks::Port> TakenPorts(const std::vector<win::Running>& programs) {
    static constexpr int kPorts[] = {80, 443, 3075, 4110, 8080, 31313, 31315, 32556, 8788};  // Start-D1ContainedBoot.ps1
    std::vector<checks::Port> taken;
    DWORD size = 0;
    GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0);
    std::vector<unsigned char> room(size + 4096);
    size = static_cast<DWORD>(room.size());
    auto* table = reinterpret_cast<MIB_TCPTABLE_OWNER_PID*>(room.data());
    if (GetExtendedTcpTable(table, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0) != NO_ERROR) return taken;
    for (const int port : kPorts) {
        for (DWORD i = 0; i < table->dwNumEntries; ++i) {
            const MIB_TCPROW_OWNER_PID& row = table->table[i];
            const u_long address = ntohl(row.dwLocalAddr);
            if (ntohs(static_cast<u_short>(row.dwLocalPort)) != port || !(address == 0 || address == INADDR_LOOPBACK || address == 0x7F4D0002)) continue;  // 127.77.0.2
            checks::Port p{port, {}};
            for (const win::Running& r : programs) {
                if (r.pid == row.dwOwningPid && r.pid > 4) p.program = r.name;
            }
            taken.push_back(p);
            break;
        }
    }
    return taken;
}

// What the rows of the setup script were made from: another game, a changed one or another release, and they do not count any more.
std::string Seal(const Where& where) {
    const std::wstring game = Wide(where.at.game) + L"\\", root = Wide(where.at.root) + L"\\";
    return where.at.game + "|" + std::to_string(win::WrittenAt(game + L"eboot.bin")) + "|" + std::to_string(win::WrittenAt(game + L"packages")) + "|" + where.at.root + "|" +
           std::to_string(win::WrittenAt(root + L"tools\\ps4_setup\\d1-tester-setup.ps1")) + "|" + where.at.Servers() + "|" + where.at.work;
}
std::wstring RowsPath() { return win::DataDir() + L"game-check.txt"; }

std::string SettingsForScripts() {
    const std::wstring file = win::DataDir() + L"this-pc.env";
    win::WriteWhole(file, "D1_SERVERS=local\n");
    return win::Utf8(file);
}

}  // namespace

std::wstring IniPath() { return win::DataDir() + L"launcher.ini"; }
std::string ReadIni() { return win::ReadText(IniPath()); }

Where FromIni(std::string_view ini) {
    Where w;
    w.at.root = Line(ini, "dev.release");
    if (w.at.root.empty()) w.at.root = win::Utf8(win::NoSlash(win::ExeDir()));
    w.at.game = Line(ini, "game_dir");
    w.at.servers = Line(ini, "dev.servers");
    w.at.python = Line(ini, "dev.python");
    w.at.bots = Line(ini, "dev.bots");
    w.at.work = Line(ini, "dev.work");
    w.runner = Wide(Line(ini, "dev.runner"));
    return w;
}
std::wstring Where::Loader() const {
    const std::wstring own = Wide(at.Native()) + L"\\openxr_loader.dll";
    if (runner.empty() || Exists(own)) return own;
    return runner.substr(0, runner.find_last_of(L"\\/") + 1) + L"openxr_loader.dll";
}

checks::Runtime FindRuntime() {
    checks::Runtime r;
    wchar_t env[2048]{};
    const DWORD n = GetEnvironmentVariableW(L"XR_RUNTIME_JSON", env, static_cast<DWORD>(std::size(env)));
    r.json = n && n < std::size(env) ? env : RegText(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Khronos\\OpenXR\\1", L"ActiveRuntime");
    r.name = checks::RuntimeName(r.json);
    const std::string body = win::ReadText(r.json, 1u << 16);
    r.jsonThere = !r.json.empty() && !body.empty();
    if (r.jsonThere) {
        const std::wstring library = checks::LibraryPath(Wide(body)), file = checks::LibraryFile(r.json, library);
        r.libraryThere = !library.empty() && (file.empty() || Exists(file));  // a bare name is searched for by Windows: it passes
    }
    return r;
}

void Quick(const Where& where, std::string_view ini, checks::Facts* f) {
    const std::wstring root = Wide(where.at.root), native = Wide(where.at.Native());
    f->missing.clear(), f->servers.clear(), f->others.clear(), f->overlays.clear(), f->rows.clear();
    const auto part = [&](const std::wstring& path, const wchar_t* name) {
        if (!Exists(path)) f->missing.push_back(name);
    };
    part(Wide(where.at.Script()), L"the start script");
    part(Wide(where.at.Shell()), L"PowerShell");
    part(root + L"\\tools\\ps4_setup\\d1-tester-setup.ps1", L"the setup script");
    if (!Exists(native + L"\\shadPS4.exe") && !Exists(native + L"\\shadPS4.exe.release")) f->missing.push_back(L"the runner");
    if (!where.runner.empty()) part(where.runner, L"the runner of dev.runner");
    for (const wchar_t* s : {L"d1-responder", L"d1-activity-host", L"shadnet-server", L"d1-oracle", L"d1-pkg"}) {
        if (!Exists(Wide(where.at.Servers()) + L"\\" + s + L".exe")) f->servers.push_back(s);
    }
    f->loader = Exists(where.Loader());
    const std::wstring python = Wide(where.at.Python()), folder = python.substr(0, python.find_last_of(L"\\/") + 1);
    f->python = Exists(python);
    f->numpy = Exists(folder + L"Lib\\site-packages\\numpy\\__init__.py") || Exists(folder + L"..\\Lib\\site-packages\\numpy\\__init__.py");
    f->bots = Exists(Wide(where.at.Bots()) + L"\\bodylab\\matchbots.py");

    f->chosen = !where.at.game.empty();
    f->gameThere = f->chosen && Exists(Wide(where.at.game) + L"\\eboot.bin");
    f->scripted = false;
    if (f->gameThere) {
        const std::string kept = win::ReadText(RowsPath());
        const size_t line = kept.find('\n');
        if (line != std::string::npos && kept.substr(0, line) == Seal(where)) f->rows = checks::ReadRows(std::string_view(kept).substr(line + 1)), f->scripted = !f->rows.empty();
    }

    const std::vector<win::Running> programs = win::Programs();
    for (const wchar_t* s : {L"d1-responder.exe", L"d1-activity-host.exe", L"shadnet-server.exe", L"d1native.exe"}) {
        for (const win::Running& r : programs) {
            if (!SameName(r.name, s) || Line(ini, "dev.others") == "ignore") continue;
            f->others.push_back(r.name);
            break;
        }
    }
    f->ports = TakenPorts(programs);
    std::vector<std::wstring> names;
    for (const win::Running& r : programs) names.push_back(r.name);
    f->overlays = sysinfo::Overlays(names);
    f->runtime = FindRuntime();
    const std::wstring data = win::DataDir();
    f->drive = data.substr(0, 2);
    ULARGE_INTEGER free{};
    f->freeBytes = GetDiskFreeSpaceExW(data.c_str(), &free, nullptr, nullptr) ? free.QuadPart : ~0ull;
    f->mode = settings::Now(ini, settings::Id::Mode), f->who = settings::Now(ini, settings::Id::Who);
    f->cardMemory = CardMemory();
    f->looked = true;
}

bool Script(const Where& where, checks::Facts* f, HANDLE stop) {
    if (!f->chosen || !f->gameThere || !f->missing.empty()) return false;
    const std::string seal = Seal(where);
    const win::Said said = win::Ask(plan::SetupWords(where.at, SettingsForScripts(), false), plan::Environment(win::Environment(), where.at, {}), Wide(where.at.root), 5 * 60 * 1000, stop);
    const std::vector<checks::Row> rows = checks::ReadRows(said.text);
    win::Log("check: the setup script %s, %zu rows%s", said.done ? "answered" : "did not end", rows.size(), said.code ? "" : ", all good");
    for (const checks::Row& r : rows) {
        if (!r.ok) win::Log("check: %s: %s", r.id.c_str(), r.detail.c_str());
    }
    if (!said.done || rows.empty()) {
        if (!said.text.empty()) win::Log("check: %s", said.text.substr(0, 1500).c_str());
        return false;
    }
    f->rows = rows, f->scripted = true;
    win::WriteWhole(RowsPath(), seal + "\n" + said.text);
    return true;
}

bool Prepare(const Where& where, HANDLE stop) {
    const win::Said said = win::Ask(plan::SetupWords(where.at, SettingsForScripts(), true), plan::Environment(win::Environment(), where.at, {}), Wide(where.at.root), 60 * 60 * 1000, stop);
    win::Log("prepare: %s, code %lu", said.done ? "ended" : "did not end", said.code);
    if (!said.done || said.code) win::Log("prepare: %s", said.text.size() > 1800 ? said.text.substr(said.text.size() - 1800).c_str() : said.text.c_str());
    DeleteFileW(RowsPath().c_str());
    return said.done && said.code == 0;
}

std::wstring StoreDir(const Where& where) {
    if (!where.at.work.empty()) return Wide(where.at.work) + L"\\staging\\player-store\\";
    const std::wstring local = win::KnownFolder(FOLDERID_LocalAppData);
    const bool old = !win::IsFolder(local + L"ProjectTiger") && win::IsFolder(local + L"d1reimagined");  // D1Paths.ps1 Get-D1UserFolder
    return local + (old ? L"d1reimagined" : L"ProjectTiger") + L"\\player-store\\";
}

// The graphics cards on the PCI bus: virtual screens (a headset's program makes some) have entries of their own there.
static std::vector<sysinfo::Gpu> Cards() {
    std::vector<sysinfo::Gpu> cards;
    const std::wstring base = L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}\\";
    for (int i = 0; i < 32; ++i) {
        wchar_t number[8];
        std::swprintf(number, 8, L"%04d", i);
        if (!sysinfo::LowerPath(RegText(HKEY_LOCAL_MACHINE, base + number, L"MatchingDeviceId")).starts_with(L"pci\\")) continue;
        sysinfo::Gpu g{RegText(HKEY_LOCAL_MACHINE, base + number, L"DriverDesc"), RegText(HKEY_LOCAL_MACHINE, base + number, L"DriverVersion"),
                       RegNumber(HKEY_LOCAL_MACHINE, base + number, L"HardwareInformation.qwMemorySize")};
        if (!g.name.empty()) cards.push_back(std::move(g));
    }
    return cards;
}
uint64_t CardMemory() {
    static const uint64_t most = [] {  // it does not change while we run
        uint64_t n = 0;
        for (const sysinfo::Gpu& g : Cards()) n = std::max(n, g.memory);
        return n;
    }();
    return most;
}

sysinfo::Lines Collect() {  // from the model's SystemInfoWin.cpp
    sysinfo::Lines lines;
    const std::wstring nt = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    const std::wstring build = RegText(HKEY_LOCAL_MACHINE, nt, L"CurrentBuildNumber");
    lines.emplace_back(L"Windows", sysinfo::WindowsLine(static_cast<unsigned>(std::wcstoul(build.c_str(), nullptr, 10)), RegText(HKEY_LOCAL_MACHINE, nt, L"DisplayVersion")));
    std::wstring cpu = RegText(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString");
    while (!cpu.empty() && cpu.back() == L' ') cpu.pop_back();
    lines.emplace_back(L"Processor", cpu.empty() ? L"unknown" : cpu);
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory)) {
        lines.emplace_back(L"Memory", std::to_wstring((memory.ullTotalPhys + (1ull << 29)) >> 30) + L" GB, " + std::to_wstring(memory.ullAvailPhys >> 30) + L" GB free");
    }
    for (const sysinfo::Gpu& g : Cards()) lines.emplace_back(L"Graphics card", sysinfo::GpuLine(g));
    const checks::Runtime runtime = FindRuntime();
    lines.emplace_back(L"Headset program", runtime.json.empty() ? L"none set" : runtime.name + (runtime.Whole() ? L"" : L" (its files are gone)"));
    return lines;
}

}  // namespace app::facts
