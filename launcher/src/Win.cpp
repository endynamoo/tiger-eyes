// SPDX-License-Identifier: GPL-2.0-or-later
#include "Win.h"

#include <shlobj.h>
#include <tlhelp32.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>

#include "name.h"

namespace app::win {
namespace {
std::wstring g_home;
std::atomic<bool> g_logStopped{false};
HANDLE g_out = nullptr;
}  // namespace

// --- Text and files -----------------------------------------------------------------------------------------------------------------------------

std::string Utf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}
std::wstring Wide(const std::string& text) {
    if (text.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), n);
    return out;
}
std::wstring WithSlash(std::wstring dir) {
    if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/') dir += L'\\';
    return dir;
}
std::wstring NoSlash(std::wstring dir) {
    while (dir.size() > 3 && (dir.back() == L'\\' || dir.back() == L'/')) dir.pop_back();
    return dir;
}

std::wstring ExePath() {
    std::wstring path(MAX_PATH, L'\0');
    DWORD n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    while (n >= path.size() && path.size() < 32768) {
        path.resize(path.size() * 2);
        n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    }
    path.resize(n);
    return path;
}
std::wstring ExeDir() {
    std::wstring dir = ExePath();
    dir.resize(dir.find_last_of(L"\\/") + 1);
    return dir;
}
std::wstring KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &path)) && path) out = WithSlash(path);
    CoTaskMemFree(path);
    return out;
}
void SetHome(const std::wstring& folder) {
    std::wstring full(32768, L'\0');
    const DWORD n = GetFullPathNameW(folder.c_str(), static_cast<DWORD>(full.size()), full.data(), nullptr);
    full.resize(n < full.size() ? n : 0);
    g_home = full.empty() ? std::wstring() : WithSlash(full);
}
bool HomeSet() { return !g_home.empty(); }
std::wstring DataDir() {
    static std::wstring made;
    std::wstring dir = g_home;
    if (dir.empty()) {
        dir = KnownFolder(FOLDERID_LocalAppData);
        if (!dir.empty()) dir += std::wstring(own::kShort) + L"\\";
    }
    if (dir != made && !dir.empty()) MakeFolder(dir), made = dir;
    return dir;
}

bool Exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }
bool IsFolder(const std::wstring& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
std::string ReadText(const std::wstring& path, uint64_t most) {
    std::string out;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return out;
    LARGE_INTEGER size{};
    if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && static_cast<uint64_t>(size.QuadPart) <= most) {
        out.resize(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        if (!ReadFile(file, out.data(), static_cast<DWORD>(out.size()), &read, nullptr)) read = 0;
        out.resize(read);
    }
    CloseHandle(file);
    return out;
}
bool WriteWhole(const std::wstring& path, const std::string& bytes) {
    const std::wstring temp = path + L".new";
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool ok = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) && written == bytes.size();
    CloseHandle(file);
    for (int tries = 0; ok && tries < 20; ++tries) {  // somebody may be reading it this very moment
        if (MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
        Sleep(10);
    }
    DeleteFileW(temp.c_str());
    return false;
}
static std::vector<std::wstring> Names(const std::wstring& pattern, bool folders) {
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileW(pattern.c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return names;
    do {
        const std::wstring name = data.cFileName;
        if (name == L"." || name == L".." || (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        if (((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) == folders) names.push_back(name);
    } while (FindNextFileW(find, &data));
    FindClose(find);
    std::sort(names.begin(), names.end());
    return names;
}
std::vector<std::wstring> Files(const std::wstring& pattern) { return Names(pattern, false); }
std::vector<std::wstring> Folders(const std::wstring& dir) { return Names(WithSlash(dir) + L"*", true); }

bool MakeFolder(const std::wstring& dir) {
    const std::wstring plain = NoSlash(dir);
    if (IsFolder(plain)) return true;
    const size_t up = plain.find_last_of(L"\\/");
    if (up != std::wstring::npos && up > 2) MakeFolder(plain.substr(0, up));
    return CreateDirectoryW(plain.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
}
bool CopyTree(const std::wstring& from, const std::wstring& to) {
    const std::wstring source = WithSlash(from), target = WithSlash(to);
    if (!CreateDirectoryW(NoSlash(target).c_str(), nullptr)) return false;
    bool ok = true;
    for (const std::wstring& f : Files(source + L"*")) ok = CopyFileW((source + f).c_str(), (target + f).c_str(), TRUE) && ok;
    for (const std::wstring& d : Folders(source)) ok = CopyTree(source + d, target + d) && ok;
    return ok;
}
void DeleteTree(const std::wstring& dir) {
    const std::wstring base = WithSlash(dir);
    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileW((base + L"*").c_str(), &data);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            const std::wstring name = data.cFileName;
            if (name == L"." || name == L"..") continue;
            const bool folder = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, link = (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
            if (folder && !link) {
                DeleteTree(base + name);
            } else if (folder) {
                RemoveDirectoryW((base + name).c_str());  // the link only, never what it points at
            } else {
                SetFileAttributesW((base + name).c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW((base + name).c_str());
            }
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    RemoveDirectoryW(NoSlash(base).c_str());
}
uint64_t WrittenAt(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)) return 0;
    return static_cast<uint64_t>(info.ftLastWriteTime.dwHighDateTime) << 32 | info.ftLastWriteTime.dwLowDateTime;
}
std::wstring Stamp() {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    wchar_t text[32];
    std::swprintf(text, 32, L"%04u%02u%02u-%02u%02u%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return text;
}

// --- The log, and a terminal ------------------------------------------------------------------------------------------------------------------------

void StopLog() { g_logStopped = true; }
void Log(_Printf_format_string_ const char* fmt, ...) {
    if (g_logStopped || DataDir().empty()) return;
    char line[2048];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    SYSTEMTIME now{};
    GetLocalTime(&now);
    char stamped[2200];
    const int n = std::snprintf(stamped, sizeof(stamped), "%04u-%02u-%02u %02u:%02u:%02u.%03u %s\r\n", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, now.wMilliseconds, line);
    const std::wstring path = DataDir() + L"launcher.log";
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info) && info.nFileSizeLow > (1u << 20)) MoveFileExW(path.c_str(), (DataDir() + L"launcher.1.log").c_str(), MOVEFILE_REPLACE_EXISTING);
    HANDLE file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(file, stamped, static_cast<DWORD>(std::clamp(n, 0, static_cast<int>(sizeof(stamped)) - 1)), &written, nullptr);
    CloseHandle(file);
}
void OpenOutput() {
    static bool opened = false;
    if (opened) return;
    opened = true;
    g_out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (g_out && g_out != INVALID_HANDLE_VALUE) return;
    g_out = nullptr;
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        g_out = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (g_out == INVALID_HANDLE_VALUE) g_out = nullptr;
    }
}
void Print(const std::wstring& text) {
    if (!g_out) return;
    const std::string line = Utf8(text) + "\r\n";
    DWORD written = 0;
    WriteFile(g_out, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
}

// --- Programs ------------------------------------------------------------------------------------------------------------------------------------------

std::vector<Running> Programs() {
    std::vector<Running> all;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return all;
    PROCESSENTRY32W p{};
    p.dwSize = sizeof(p);
    for (BOOL more = Process32FirstW(snapshot, &p); more; more = Process32NextW(snapshot, &p)) all.push_back({p.th32ProcessID, p.szExeFile});
    CloseHandle(snapshot);
    return all;
}
std::wstring PathOf(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    std::wstring path(32768, L'\0');
    DWORD n = static_cast<DWORD>(path.size());
    path.resize(QueryFullProcessImageNameW(process, 0, path.data(), &n) ? n : 0);
    CloseHandle(process);
    return path;
}
uint64_t BornAt(HANDLE process) {
    FILETIME born{}, gone{}, kernel{}, user{};
    if (!GetProcessTimes(process, &born, &gone, &kernel, &user)) return 0;
    return static_cast<uint64_t>(born.dwHighDateTime) << 32 | born.dwLowDateTime;
}
plan::Pairs Environment() {
    plan::Pairs pairs;
    wchar_t* block = GetEnvironmentStringsW();
    for (const wchar_t* at = block; at && *at; at += wcslen(at) + 1) {
        const std::wstring entry = at;
        const size_t eq = entry.find(L'=', 1);  // "=C:=C:\x" is Windows' own
        if (eq != std::wstring::npos) pairs.emplace_back(Utf8(entry.substr(0, eq)), Utf8(entry.substr(eq + 1)));
    }
    if (block) FreeEnvironmentStringsW(block);
    return pairs;
}

Job::Job() {
    job_ = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (job_) SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
}
Job::~Job() {
    if (job_) CloseHandle(job_);
}
int Job::Alive() const {
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION info{};
    return job_ && QueryInformationJobObject(job_, JobObjectBasicAccountingInformation, &info, sizeof(info), nullptr) ? static_cast<int>(info.ActiveProcesses) : 0;
}
void Job::End() {
    if (!job_) return;
    TerminateJobObject(job_, 1);
    for (int i = 0; i < 100 && Alive(); ++i) Sleep(50);
}

DWORD Child::Code() const {
    DWORD code = 0;
    return process && GetExitCodeProcess(process, &code) ? code : 0xFFFFFFFF;
}
void Child::Close() {
    if (process) CloseHandle(process);
    process = nullptr;
}

// One word of a command line, as CommandLineToArgvW reads it back.
static std::wstring Quoted(const std::wstring& word) {
    if (!word.empty() && word.find_first_of(L" \t\"") == std::wstring::npos) return word;
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (const wchar_t c : word) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        out.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0, out += c;
    }
    out.append(slashes * 2, L'\\');
    return out + L"\"";
}

Child Start(const plan::Words& words, const plan::Pairs& env, const std::wstring& folder, const Job& job, HANDLE out, bool low) {
    Child child;
    if (words.empty() || !job.handle()) return child;
    std::wstring line;
    for (const std::string& w : words) line += (line.empty() ? L"" : L" ") + Quoted(Wide(w));
    // Windows wants the names in order, whatever their case.
    std::vector<std::pair<std::wstring, std::wstring>> sorted;
    for (const auto& [k, v] : env) sorted.emplace_back(Wide(k), Wide(v));
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return CompareStringOrdinal(a.first.c_str(), -1, b.first.c_str(), -1, TRUE) == CSTR_LESS_THAN; });
    std::wstring block;
    for (const auto& [k, v] : sorted) block += k + L"=" + v, block += L'\0';
    block += L'\0';

    HANDLE nothing = INVALID_HANDLE_VALUE;
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    nothing = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
    HANDLE jobs[] = {job.handle()}, passed[] = {nothing, out ? out : nothing};
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 2, 0, &size);
    std::vector<unsigned char> room(size);
    auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room.data());
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = nothing, si.StartupInfo.hStdOutput = si.StartupInfo.hStdError = out ? out : nothing;
    PROCESS_INFORMATION pi{};
    if (InitializeProcThreadAttributeList(list, 2, 0, &size)) {
        // In the job from its first moment on, and with those two handles and no other of ours.
        const bool ready = UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, jobs, sizeof(jobs), nullptr, nullptr) &&
                           UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, passed, (out ? 2 : 1) * sizeof(HANDLE), nullptr, nullptr);
        si.lpAttributeList = list;
        if (ready && CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE,
                                    CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT | (low ? BELOW_NORMAL_PRIORITY_CLASS : 0), block.data(),
                                    folder.empty() ? nullptr : NoSlash(folder).c_str(), &si.StartupInfo, &pi)) {
            CloseHandle(pi.hThread);
            child.process = pi.hProcess, child.pid = pi.dwProcessId;
        } else {
            Log("start: %s could not be started (Windows error %lu)", words[0].c_str(), GetLastError());
        }
        DeleteProcThreadAttributeList(list);
    }
    if (nothing != INVALID_HANDLE_VALUE) CloseHandle(nothing);
    return child;
}
HANDLE OutFile(const std::wstring& path) {
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    return file == INVALID_HANDLE_VALUE ? nullptr : file;
}

Said Ask(const plan::Words& words, const plan::Pairs& env, const std::wstring& folder, DWORD ms, HANDLE stop) {
    Said said;
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE read = nullptr, write = nullptr;
    if (!CreatePipe(&read, &write, &inherit, 0)) return said;
    SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
    Job job;
    Child child = Start(words, env, folder, job, write, true);
    CloseHandle(write);
    said.started = static_cast<bool>(child);
    const ULONGLONG until = GetTickCount64() + ms;
    bool open = said.started;
    while (open) {
        DWORD there = 0;
        if (!PeekNamedPipe(read, nullptr, 0, nullptr, &there, nullptr)) break;  // everybody who could write is gone
        if (there) {
            char piece[8192];
            DWORD got = 0;
            if (!ReadFile(read, piece, sizeof(piece), &got, nullptr) || !got) break;
            if (said.text.size() < (8u << 20)) said.text.append(piece, got);
            continue;
        }
        if (child.Done()) {  // what it started in turn may live on: its own words are all there
            DWORD rest = 0;
            if (!PeekNamedPipe(read, nullptr, 0, nullptr, &rest, nullptr) || !rest) break;
            continue;
        }
        if (GetTickCount64() >= until || (stop && WaitForSingleObject(stop, 0) == WAIT_OBJECT_0)) open = false;
        else Sleep(20);
    }
    if (said.started) {
        said.done = child.Done(open ? 5000 : 0);
        said.code = said.done ? child.Code() : 0xFFFFFFFF;
    }
    job.End();
    child.Close();
    CloseHandle(read);
    return said;
}

}  // namespace app::win
