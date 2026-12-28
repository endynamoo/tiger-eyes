// SPDX-License-Identifier: GPL-2.0-or-later
// One session, from the look before it to the last program ended. It is kept by a program of its own (`--start`), with the window or without one: the
// window may be closed and opened again while the game runs, and only reads what the keeper writes (session.txt in the launcher's folder).
//
// What the keeper starts: the release's own start script (which starts the servers and the game) and the AI players' watcher. Both lie in jobs of the
// keeper's. When the game ends, or somebody presses Stop, or the keeper itself is ended, all of that ends, and nothing else does: it looks for no
// program by its name.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Facts.h"
#include "RunLog.h"

namespace app::session {

using runlog::State;
State Read();                // two small files: quick

struct Options {
    bool window = false;     // started from the window: after a bad end that opens on its Report page
    bool dryRun = false;     // says what it would do, starts nothing
};
// The keeper: returns when the session is over. 0: it was good. 1: it was not. 2: it did not start.
int Keep(const Options& options);

bool Begin();                // the window's Play: starts the keeper. False: Windows would not
bool Stop();                 // asks the keeper to end the session. False: there is none

// --- Your Guardian, as the servers keep it on this PC ---
struct Backup {
    std::wstring name;       // "20261227-203112"
};
std::vector<Backup> Backups();                                            // oldest first
bool BackUp(const facts::Where& where);                                   // into the launcher's folder; true as well when there is nothing yet
bool PutBack(const facts::Where& where, const std::wstring& name);        // that one again; the present one is backed up first
bool StartOver(const facts::Where& where);                                // the present one is moved to the backups: the game makes a new one
std::vector<std::wstring> ToPrune(std::vector<std::wstring> names, size_t keep);  // all but the first and the newest `keep`

// The runner of dev.runner in the place of the release's own, and the release's own back: as d1-native-run.py does, under the same names, so either
// puts right what the other had to leave.
class Borrowed {
public:
    Borrowed(const facts::Where& where);
    ~Borrowed() { Return(); }
    bool Put(std::wstring* why);
    void Return();
    static bool Restore(const std::wstring& native);  // what a session that was cut off left
private:
    std::wstring native_, runner_, loader_;
    bool put_ = false, putLoader_ = false;
};

}  // namespace app::session
