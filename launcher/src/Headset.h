// SPDX-License-Identifier: GPL-2.0-or-later
// Asks the headset's program whether a headset is connected, through OpenXR: an instance, no session, no picture. It is asked in a program of its own
// (`--headset`), because a runtime may take long, hang, or start other programs: the window never waits for it, and nothing of it stays in here.
// Nobody is asked by just opening the launcher: only the button Ask and a start in VR do it.
#pragma once

#include <windows.h>

#include <string>

#include "Checks.h"

namespace app::headset {

using checks::Seen;

Seen Ask(const std::wstring& loader, DWORD ms, HANDLE stop = nullptr);  // up to `ms`: never on the window's thread
int Child(const std::wstring& loader);                                  // the program of its own; its exit code
Seen Read(const std::string& text);                                     // what that wrote

}  // namespace app::headset
