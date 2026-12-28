// SPDX-License-Identifier: GPL-2.0-or-later
// The launcher's hands on Windows: text and files, its log, and programs it starts. Everything it starts lies in a job of its own, so it can be ended
// with all it started in turn, and nothing else can. Text and files follow RubiconVR's launcher (MIT, same author, ../LICENSE-MIT.txt), src/launcher/Launcher.cpp.
#pragma once

#include <sal.h>
#include <windows.h>

#include <shtypes.h>

#include <cstdint>
#include <string>
#include <vector>

#include "Plan.h"

namespace app::win {

std::string Utf8(const std::wstring& text);
std::wstring Wide(const std::string& text);
std::wstring WithSlash(std::wstring dir);
std::wstring NoSlash(std::wstring dir);

std::wstring ExePath();
std::wstring ExeDir();                      // with its backslash
void SetHome(const std::wstring& folder);   // --home: another folder in place of the one in %LOCALAPPDATA%
bool HomeSet();
std::wstring DataDir();                     // with its backslash; made when it is missing. Empty: Windows does not tell
std::wstring KnownFolder(REFKNOWNFOLDERID id);

bool Exists(const std::wstring& path);
bool IsFolder(const std::wstring& path);
std::string ReadText(const std::wstring& path, uint64_t most = 16u << 20);  // empty when missing or larger
bool WriteWhole(const std::wstring& path, const std::string& bytes);        // never a half-written file
std::vector<std::wstring> Files(const std::wstring& pattern);               // names, sorted; no folders, no links
std::vector<std::wstring> Folders(const std::wstring& dir);                 // the same for folders
bool MakeFolder(const std::wstring& dir);                                   // with those above it
bool CopyTree(const std::wstring& from, const std::wstring& to);            // `to` is new. Skips links
void DeleteTree(const std::wstring& dir);                                   // a link in it is removed, not followed
uint64_t WrittenAt(const std::wstring& path);                               // FILETIME; 0: not there
std::wstring Stamp();                                                       // "20261227-203112"

void Log(_Printf_format_string_ const char* fmt, ...);  // launcher.log in DataDir()
void StopLog();
void Print(const std::wstring& line);       // for whoever started us from a terminal, and to the log
void OpenOutput();

// --- Programs ---------------------------------------------------------------------------------------------------------------------------------

struct Running {
    DWORD pid = 0;
    std::wstring name;
};
std::vector<Running> Programs();
std::wstring PathOf(DWORD pid);                     // empty: Windows does not say
uint64_t BornAt(HANDLE process);                    // FILETIME

plan::Pairs Environment();                          // this program's own

// A job: whatever is started in it ends with it, at the latest when this program ends, however that comes about.
class Job {
public:
    Job();
    ~Job();
    Job(const Job&) = delete;
    Job& operator=(const Job&) = delete;
    HANDLE handle() const { return job_; }
    int Alive() const;                              // how many of its programs run
    void End();                                     // all of them, now
private:
    HANDLE job_ = nullptr;
};

struct Child {
    HANDLE process = nullptr;
    DWORD pid = 0;
    explicit operator bool() const { return process != nullptr; }
    bool Done(DWORD waitMs = 0) const { return !process || WaitForSingleObject(process, waitMs) == WAIT_OBJECT_0; }
    DWORD Code() const;
    void Close();
};
// Starts it without a window, in the job, its words going to `out` (a file's or a pipe's handle that may be inherited, or none). `low`: below normal priority.
Child Start(const plan::Words& words, const plan::Pairs& env, const std::wstring& folder, const Job& job, HANDLE out = nullptr, bool low = false);
HANDLE OutFile(const std::wstring& path);           // a new file for that

struct Said {
    bool started = false, done = false;             // done: it ended by itself in time
    DWORD code = 0;
    std::string text;
};
// Starts it, waits, and has what it wrote. After `ms` it is ended with all it started. `stop`: an event that ends the wait early, or none.
Said Ask(const plan::Words& words, const plan::Pairs& env, const std::wstring& folder, DWORD ms, HANDLE stop = nullptr);

}  // namespace app::win
