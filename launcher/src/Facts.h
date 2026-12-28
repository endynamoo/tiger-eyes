// SPDX-License-Identifier: GPL-2.0-or-later
// Finds the facts for Checks.h, and where everything lies. Reads only; what starts a program (the setup script) says so.
#pragma once

#include <windows.h>

#include <string>

#include "Checks.h"
#include "Plan.h"
#include "kit/SystemInfo.h"

namespace app::facts {

// Out of launcher.ini. A player has one line of it, game_dir. The lines dev.* are for whoever builds this: the release's folder (else ours), a runner
// put in the place of the release's own for each session, servers, a Python with numpy, the bots' folder, another place for the game's working files.
// dev.others=ignore: somebody else's session on this PC is no reason not to start (the tests play with stand-ins beside one).
struct Where {
    plan::Folders at;
    std::wstring runner;       // dev.runner; empty: the release's own
    std::wstring Loader() const;  // openxr_loader.dll beside the runner that will run
};
std::wstring IniPath();
std::string ReadIni();
Where FromIni(std::string_view ini);

// Well under a tenth of a second. The rows of the setup script as they were the last time, if the game has not changed since.
void Quick(const Where& where, std::string_view ini, checks::Facts* f);
// Asks the setup script: some seconds, never on the window's thread. False: it did not answer. The rows are kept for Quick.
bool Script(const Where& where, checks::Facts* f, HANDLE stop = nullptr);
// "Prepare": the script makes what the servers read out of the game, in the game's working folder. Minutes.
bool Prepare(const Where& where, HANDLE stop = nullptr);

checks::Runtime FindRuntime();
uint64_t CardMemory();         // of the graphics card that has the most
sysinfo::Lines Collect();      // Windows, processor, memory, graphics card, the headset's program: for a report

// Where the player's own Guardian is kept: the folder the servers use when nothing is said (D1_STORE_DIR).
std::wstring StoreDir(const Where& where);

}  // namespace app::facts
