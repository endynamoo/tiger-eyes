<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# The launcher

One program, one window, one big button that says the next thing to do. It sets nothing up in Windows, sends nothing and fetches nothing.
What the project is, how it follows upstream and what a release holds: [docs/TIGER-EYES.md](../docs/TIGER-EYES.md).

The project's name is a working name and stands in one file, [Name.cmake](Name.cmake). The program's name, its folder in `%LOCALAPPDATA%`, its window and
every sentence follow from it; `tests/test_own_launcher.py` refuses it anywhere else in this folder.

## Build and test

Visual Studio 2022 or newer with C++, and CMake. Nothing is fetched.

```powershell
cmake -S launcher -B launcher/build -DOPENXR_INCLUDE=<a folder with openxr/openxr.h>
cmake --build launcher/build --config Release -j 4
ctest --test-dir launcher/build -C Release --output-on-failure
python -m unittest tests.test_own_launcher tests.test_crucible_bots_settings
```

Without `OPENXR_INCLUDE` it builds as well, and cannot ask whether a headset is there; the game still asks by itself. The icon is drawn while it is built
(`tools/MakeIcon.cpp`), so no picture lies in the repository.

## The folder it lives in

It lies at the root of a folder shaped like an upstream release: `tools/`, `ps4/`, `lab/` and `missions/` from the repository; `bin/native` with our runner under
the name `shadPS4.exe`, which upstream's scripts look for; `bin/servers`, `bin/pwsh`, `bin/node`, `bin/python`. `tools/Make-TryFolder.ps1` makes one to try out of a
checkout, an installed upstream release and your own builds.

Without such a folder, say where things are in `launcher.ini` (System, The launcher's folder). A player never needs these lines:

| Line | |
|---|---|
| `dev.release` | the release's folder, in place of the launcher's own |
| `dev.runner` | a runner that is put in the place of the release's own for each session; the release's own is put back afterwards, or at the next start if that one was cut off. The same way and the same names as `d1-native-run.py` |
| `dev.servers`, `dev.python`, `dev.bots` | servers, a Python with numpy, `lab/crucible-bots`, from elsewhere |
| `dev.work` | another place for the game's working files, saves and what the AI players remember |
| `dev.others=ignore` | start although somebody else's session is on: for tests with stand-ins |
| `D1_...=` | any setting of the runner that has no switch here ([native/README.md](../native/README.md)). Lines that lead to other servers do not count |

## Words for a terminal

| | |
|---|---|
| `--start` | a whole session without a window; each step is a line. Exit code 0 good, 1 it ended badly, 2 it did not start |
| `--dry-run` | what a start would do, and what upstream's start script says to it. Starts nothing |
| `--stop`, `--check`, `--report` | end the session; the checks of the System page; make the report |
| `--page NAME` | open the window there |
| `--shot NAME FILE.png [--percent 150] [--tall] [--size 720x480]` | draw a page into a picture with made-up values: `Home.NoGame`, `VR.Monitor`, `"Home+AI players"` (its list open). `--shot all FOLDER` draws everything at three sizes and names each text that does not fit |
| `--home FOLDER` | that folder in place of its own in `%LOCALAPPDATA%`; with any word |

It is a window's program: in PowerShell write `| Out-Host` behind it to wait for its words.

## What a start does

1. **Looks** (`src/Checks.h`, `src/Facts.cpp`): its own files; the game's folder and build 56578, by upstream's own setup script, which knows the pins (remembered until the
   game changes); somebody else's session; ports; for VR the OpenXR runtime and whether a headset answers. One sentence and one button for whatever stops it.
2. **Backs up your Guardian**, the first one and the ten newest.
3. **Writes what this start is** (`src/Plan.h`): the settings file, a profile over the session's own, the environment. `D1_SERVERS=local` is always in it, and a plan
   that says anything else is not started.
4. **Runs `tools/launcher/Start-D1Session.ps1`** in the release's own PowerShell, then the AI players' watcher.
5. **Watches** (`src/Session.cpp`, `src/RunLog.h`): how far the game came, what went wrong, its frame rate.
6. **Ends all of it** when the game ends, when you press Stop, or when it is ended itself.

A program of its own does this, the same as `--start`. The window may be closed meanwhile; it reads `session.txt`. Everything a session starts lies in a Windows job object of
that program's, from its first moment on: when the job goes, they go, and it never looks for a program by its name to end it.

## Files it writes

In `%LOCALAPPDATA%\<short name>`: `launcher.ini` (only what differs from the defaults), `launcher.log`, `session.txt` and `runs\` (how the last twenty went),
`guardian-backups\`, `reports\`, `game-check.txt`, `session\`. In the release's folder: one profile in `tools/launcher` while a session starts. Nothing in the registry, no service,
no firewall rule, no hosts entry, never elevated.

**The report** is one zip in `reports\`, made when you press for it. Every text passes `src/kit/Scrub.h`: your Windows name, the PC's name, your folders, network and
e-mail addresses go. Never in it: saves, pictures, tickets, anything of the game's (`Allowed` in `src/Report.cpp` is an allow-list). Nobody but you sends it.

## The look

The system is RubiconVR's (its docs/LAUNCHER-DESIGN.md): dark, thin-lined, square, Bahnschrift and Segoe UI, one accent. Ours differ in the colours (`src/kit/Look.h`) and the
sign (`src/Art.h`): the ground is a green-black, the accent `#B9E04A`, the light a cat's eye throws back at night, and the sign is a tiger's eye with three stripes at each side
that run towards it. Drawn from code; nothing of the game, nobody else's logo.

1. **One look tells you whether you can play.** The big button says the next thing to do.
2. **The accent means "lit" or "do this next".** Never "all is well": what is fine is white and quiet.
3. **A problem stands beside the button that mends it.** One word on a button.
4. **Nothing happens without a press**: no pop-up, no look for updates. A headset's program is not even asked, for asking wakes it.
5. **About the game it says: choose the folder it is in.** Nothing else.

A page is one function that lists what is on it from top to bottom (`src/kit/Kit.h`); it has no coordinates. New settings go into `src/Settings.h`, one line each, with the
flask (`test`) until somebody has seen them in the game, and `waits` while they cannot be had: then the row is shown and says so, and nothing of it is handed on. Two wait now:

- **Both eyes at once** (`D1_VR=3`), for its first time in a headset. `kBothEyesAtOnce` in `src/Settings.h` is the one place: once it is `true`, Stereo sends 3, and the eyes in turn (2) are
  what somebody can go back to. Until then the line `D1_VR=3` in `launcher.ini` tries it.
- **The AI players' chat**, for the merge of `study-talk`. A test fails when that is there.

## Where the code is from

`src/kit/` and the tests marked MIT are from [RubiconVR](https://github.com/endynamoo/rubiconvr) at `2f44cb2`, by the same author, with their notice in [LICENSE-MIT.txt](LICENSE-MIT.txt). The rest
is GPL-2.0-or-later like the project.
