// SPDX-License-Identifier: GPL-2.0-or-later
// The player's report: one zip in the launcher's own folder, made when the player asks for it and sent by nobody but the player. Every text in it passes
// the cleaner (kit/Scrub.h); there is no other way in. After RubiconVR's (MIT, same author, ../LICENSE-MIT.txt), src/launcher/Report.h and ReportMake.cpp.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Facts.h"

namespace app::report {

struct Item {
    std::wstring name;  // in the zip
    std::wstring what;  // for the player: what it is
    uint64_t bytes = 0;
};
struct Made {
    bool ok = false;
    std::wstring zip, folder;  // the file, and where it lies
    std::wstring why;          // when !ok, for the player
    std::vector<Item> items;
    std::wstring summary;      // report.txt, as it is in the zip
};
using Lines = std::vector<std::pair<std::wstring, std::wstring>>;

// Some seconds: never on the window's thread. `run`: the last session's folder; empty: none.
Made Make(const facts::Where& where, const std::wstring& run, const Lines& system);

// A file of a session's folder that may go in, by its path in there. Logs, and small files by their exact names; never a save, a picture, a key, or
// anything of the game's.
bool Allowed(std::string_view path);

}  // namespace app::report
