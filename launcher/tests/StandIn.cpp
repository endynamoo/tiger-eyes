// SPDX-License-Identifier: GPL-2.0-or-later
// Plays a whole release for tests/session_selftest.cpp: the test lays copies of this program where PowerShell and Python lie, and each copy does what its
// name says. As PowerShell it answers the setup script's question and plays the start script, the boot, a server and the game. None of its programs has
// the name of a real one (stand_game.exe, stand_server.exe), so a real session on the same PC is neither found nor disturbed. It writes what it was told
// into told-*.txt in the release's folder. STANDIN_* in the environment say what goes wrong.
#include <windows.h>

#include <shellapi.h>

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

std::wstring Env(const wchar_t* name) {
    wchar_t text[4096]{};
    const DWORD n = GetEnvironmentVariableW(name, text, 4096);
    return n < 4096 ? text : L"";
}
std::string Narrow(const std::wstring& w) {
    std::string s;
    for (const wchar_t c : w) s += static_cast<char>(c < 128 ? c : L'?');
    return s;
}
void Write(const std::wstring& path, const std::string& text) { std::ofstream(path, std::ios::binary) << text; }
std::string Read(const std::wstring& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
bool There(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }
HANDLE Start(const std::wstring& exe, const std::wstring& words, DWORD* pid = nullptr) {
    std::wstring line = L"\"" + exe + L"\" " + words;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return nullptr;
    CloseHandle(pi.hThread);
    if (pid) *pid = pi.dwProcessId;
    return pi.hProcess;
}

int Setup(const std::vector<std::wstring>& words, const std::wstring& root) {
    const bool make = words.back() == L"-MakeManifest";
    if (make) return Write(root + L"\\prepared", "yes"), 0;
    std::printf("{\"servers\":\"local\"}\n");
    const std::wstring bad = There(root + L"\\prepared") ? L"" : Env(L"STANDIN_ROW");
    for (const wchar_t* id : {L"pwsh", L"game", L"eboot_pin", L"param_sfo", L"packages", L"modules", L"manifest", L"eboot_elf", L"emulator", L"servers"})
        std::printf("{\"check\":\"%ls\",\"ok\":%s,\"detail\":\"stand-in\",\"fix\":\"\"}\n", id, bad == id ? "false" : "true");
    return bad.empty() ? 0 : 1;
}

int Script(const std::vector<std::wstring>& words, const std::wstring& root) {
    std::wstring name, settings;
    bool dry = false;
    std::string told;
    for (size_t i = 0; i < words.size(); ++i) {
        told += Narrow(words[i]) + "\n";
        if (words[i] == L"-Name") name = words[i + 1];
        if (words[i] == L"-Settings") settings = words[i + 1];
        dry = dry || words[i] == L"-DryRun";
    }
    for (const wchar_t* v : {L"D1_GAME", L"D1_SHADPS4", L"D1_LAUNCHER_NATIVE", L"D1_LAUNCHER_SERVERS", L"D1_SERVER_BIN", L"D1_SERVERS", L"D1_LAUNCHER_RELAY_URL", L"D1_PATHS_CONFIG"})
        told += Narrow(v) + "=" + Narrow(Env(v)) + "\n";
    told += "--- settings\n" + Read(settings) + "--- profile\n" + Read(Env(L"D1_LAUNCHER_PROFILE"));
    told += "--- runner\n" + Read(root + L"\\bin\\native\\shadPS4.exe").substr(0, 40) + "\n";
    Write(root + L"\\told-script.txt", told);
    if (dry) return std::printf("READY\n"), 0;
    if (Env(L"STANDIN_REFUSE") == L"1") return std::printf("Refusing: server ports already in use: 0.0.0.0:80 (x.exe).\n"), 1;
    const std::wstring config = Env(L"D1_PATHS_CONFIG"), staging = config.substr(0, config.rfind(L'\\')) + L"\\staging";
    const std::wstring run = staging + L"\\full-game\\20260101-000000-" + name;
    for (const std::wstring& dir : {staging, staging + L"\\full-game", run, run + L"\\boot", staging + L"\\player-store-" + name}) CreateDirectoryW(dir.c_str(), nullptr);
    Write(staging + L"\\player-store-" + name + L"\\account-1.json", "{}");
    Write(run + L"\\plan.txt", "stand-in");
    DWORD pid = 0;
    HANDLE boot = Start(root + L"\\bin\\pwsh\\pwsh.exe", L"--boot \"" + run + L"\" \"" + root + L"\"", &pid);
    if (!boot) return 3;
    std::printf("contained boot started (pid %lu): pwsh ...\n", pid);
    std::printf("run folder: %ls (manifest.json, server.env, emulator.env)\n", run.c_str());
    return 0;
}

int Boot(const std::wstring& run, const std::wstring& root) {
    const std::wstring stop = run + L"\\boot\\stop";
    Start(root + L"\\stand_server.exe", L"--server");
    if (Env(L"STANDIN_REFUSE") == L"2") {
        Sleep(300);
        Write(run + L"\\boot-refused.txt", "Refusing: the emulator did not confirm the contained network (none in 60 s); it was stopped");
        return 1;
    }
    HANDLE game = Start(root + L"\\stand_game.exe", L"--game \"" + root + L"\"");
    if (Env(L"STANDIN_DIE") == L"1") {  // the boot goes down with everything it had
        Sleep(700);
        TerminateProcess(game, 1);
        return 1;
    }
    while (WaitForSingleObject(game, 50) == WAIT_TIMEOUT && !There(stop)) {
    }
    DWORD code = 0;
    const bool itself = WaitForSingleObject(game, 0) == WAIT_OBJECT_0;
    GetExitCodeProcess(game, &code);
    if (!itself) TerminateProcess(game, 1);
    CopyFileW((root + L"\\bin\\native\\user\\log\\shad_log.txt").c_str(), (run + L"\\boot\\emulator.log").c_str(), FALSE);
    char text[256];
    std::snprintf(text, sizeof(text), "\xEF\xBB\xBF{\"endedUtc\": \"2026-01-01T00:00:00Z\", \"emulatorExitedByItself\": %s, \"emulatorExitCode\": %s, \"refused\": []}", itself ? "true" : "false",
                  itself ? std::to_string(static_cast<int>(code)).c_str() : "null");
    Write(run + L"\\boot\\receipt.json", text);
    return 0;  // and leaves its server behind: the launcher has to end that
}

int Game(const std::wstring& root) {
    for (const wchar_t* dir : {L"\\bin\\native\\user", L"\\bin\\native\\user\\log"}) CreateDirectoryW((root + dir).c_str(), nullptr);
    std::ofstream log(root + L"\\bin\\native\\user\\log\\shad_log.txt", std::ios::binary);
    log << "D1 contained network: 10.77.0.2 -> 127.77.0.2\n[vk] a card: Vulkan ready, window\n[shadnet] signed in as X\n" << std::flush;
    if (Env(L"STANDIN_PICTURE") != L"0") log << "[vk] first frame drawn by the renderer is on screen\nEntering state 'bootflow:start' for player 0\nEntering state 'setup:orbit' for player 0\n" << std::flush;
    if (Env(L"D1_VR") == L"") log << "[rate] last 10 s: 60.0 frames/s, the engine\n" << std::flush;
    const int ms = _wtoi(Env(L"STANDIN_MS").c_str());
    Sleep(ms ? static_cast<DWORD>(ms) : 1500);
    return static_cast<int>(wcstoul(Env(L"STANDIN_CODE").c_str(), nullptr, 0));
}

}  // namespace

int main() {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> words(argv + 1, argv + argc);
    wchar_t own[2048]{};
    GetModuleFileNameW(nullptr, own, 2048);
    std::wstring self = own;
    if (words.empty()) return 2;
    if (words[0] == L"--server") return Sleep(120000), 0;
    if (words[0] == L"--boot") return Boot(words[1], words[2]);
    if (words[0] == L"--game") return Game(words[1]);
    std::wstring root = self;  // <root>\bin\pwsh\pwsh.exe, <root>\bin\python\python.exe
    for (int i = 0; i < 3; ++i) root = root.substr(0, root.rfind(L'\\'));
    if (self.ends_with(L"\\python.exe")) {
        std::string told;
        for (const std::wstring& w : words) told += Narrow(w) + "\n";
        for (const wchar_t* v : {L"CB_PVE_BOTS", L"CB_FRIENDS", L"CB_PEOPLE_MIX", L"CB_MIND", L"D1_RUN_STAGING"}) told += Narrow(v) + "=" + Narrow(Env(v)) + "\n";
        Write(root + L"\\told-players.txt", told + Read(Env(L"CB_SETTINGS")));
        return Sleep(120000), 0;
    }
    for (size_t i = 0; i + 1 < words.size(); ++i) {
        if (words[i] != L"-File") continue;
        if (words[i + 1].ends_with(L"d1-tester-setup.ps1")) return Setup(words, root);
        if (words[i + 1].ends_with(L"Start-D1Session.ps1")) return Script(words, root);
    }
    return 2;
}
