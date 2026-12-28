<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# Tiger Eyes: the plan

A project of its own, built on [Project Tiger](https://github.com/p3n1cillin/project-tiger-source): Destiny 1 on your own PC, with people to play with when nobody is there, and from the
inside with a VR headset. The name stands in the [README](../README.md), here, and for the launcher in one file
([launcher/Name.cmake](../launcher/Name.cmake)).

Unofficial. Bungie and Sony have not made it, do not support it and have nothing to do with it. Project Tiger's people have not checked it either: what goes wrong here is ours, and is
reported here, not there.

- [What it is and is not](#what-it-is-and-is-not)
- [How it follows upstream](#how-it-follows-upstream)
- [What a release contains](#what-a-release-contains)
- [Licences and credit](#licences-and-credit)
- [No Python to install](#no-python-to-install)
- [The launcher beside its model](#the-launcher-beside-its-model)
- [What is next](#what-is-next)

## What it is and is not

| It is | It is not |
|---|---|
| Project Tiger's servers and native runner, on this PC | a way to anybody's servers. The launcher has no setting for one |
| AI players with names, tastes and a memory of you | AI players on the project's shared servers, ever |
| VR through OpenXR: a large flat screen, or stereo | finished: stereo and the AI players are early versions, and marked so |
| a place where things are tried first | a fork that keeps things to itself: what works goes upstream |

**No telemetry.** The launcher has no network code; a test reads its sources for it. Discord's status is off unless you switch it on.

**About the game it says one thing: choose the folder it is in.** It never downloads, decrypts or links to game files, and does not explain where one gets them. Upstream's setup script reads
the chosen copy once and writes two lists the servers need, on this PC (the button *Prepare*).

## How it follows upstream

| Branch | What | Goes upstream |
|---|---|---|
| `main` | upstream's `main`, untouched | - |
| one branch a feature (`bots-*`, `native-*`, `study-*`, ...) | from upstream's `main`, or from the feature it needs; small enough to be read | **yes**: each stays a pull request that could be sent today |
| `all-features` | all of them merged; what is played with | no: only merges |
| `tiger-eyes` | `all-features`, and what makes this a project: `launcher/`, this page, how releases are made | no |
| `media` | the README's clips and nothing else, with no history in common: no picture of the game lies in the source | never |

Rules:

1. **A change to a file upstream has goes on a feature branch**, never on `tiger-eyes` alone. The one exception is `README.md`: ours is another page, so at a merge
   ours stays, and what is new in theirs is read for what ours has to say. Here everything new lies in files upstream does not have, so a merge cannot collide with it.
2. **Merge, do not rebase**, and in one direction: `upstream/main` → feature branches → `all-features` → `tiger-eyes`.
3. **At least once a week, and before each release**: fetch upstream, merge, run the tests, play one session of each kind (monitor, stereo, a match, a strike). Upstream releases nearly every day; we do not
   have to follow each one, but never fall behind the release whose servers and scripts we ship.
4. **What upstream takes, leaves**: once merged there, the branch is deleted here and comes back with the next merge.
5. **A bug found here that upstream has too** is mended on a branch from their `main` first.
6. `tests/test_own_launcher.py` compares our start with `d1-native-run.py` text for text, so a change upstream makes to it shows at the next merge.

Two small changes to the AI players came with the launcher and belong on a feature branch: `CB_SETTINGS` and `CB_PEOPLE_MIX` (`matchbots.py`, `people.py`), and `friends.py json`.

## What a release contains

A zip with one folder. It is unpacked and opened; there is no installer.

| In it | From |
|---|---|
| the launcher | `launcher/`, built from the tag |
| `bin/native/`: the runner, `openxr_loader.dll`, SDL3, OpenSSL's two libraries, `mods/` | our build of `native/`; the others pinned by their hash |
| `bin/servers/`: `d1-responder`, `d1-activity-host`, `shadnet-server`, `d1-oracle`, `d1-pkg`, `d1-world-geometry` | our build of `ps4/d1-server/`. **Not `d1-relay`**: its only use is other servers |
| `bin/pwsh/`, `bin/node/`, `bin/python/` with numpy | the official packages, pinned by their hash as in `tools/release/New-TesterRelease.ps1` |
| `tools/`, `ps4/` (profiles, fixtures, patches), `lab/crucible-bots/`, `missions/`, `third-party/` | the tag, only what a session needs |
| `RELEASE.txt`, `SHA256SUMS.txt`, licences and notices | made with it |

**Never in it**, and the script that packs it has to refuse it: files of the game or made from them (packages, `eboot`, `.elf`, manifests, dumps, captures, pictures of it), saves, sign-in tickets, keys, `paths.json`,
`config.json`, `launcher.ini`, anybody's logs or runs, what the bots learned on somebody's PC (`navmesh-*`, `walked-*`, `people.json`); the relay and any address of other servers; Project Tiger's logo and artwork
(`branding/`, `tools/launcher/ui`, `Destiny.exe`); the PS3 route (`server/`, `scripts/rpcs3*`, `patches/rpcs3*`), which has another licence, below; local paths.

It should be packed by upstream's own script with a switch for our list, so there is one list of pins. Until then `launcher/tools/Make-TryFolder.ps1` makes a folder to try, not to pass on.

## Licences and credit

- **The whole is GPL-2.0-or-later.** That is so only while the PS3 route stays out: those files are GPL-2.0-only. The "or later" is needed: Apache-2.0 parts (OpenSSL, crates in the servers) go together with
  version 3 of the GPL, not with version 2.
- **The source** of each release is its tag, public before the zip is, with the exact commit in `RELEASE.txt`.
- **MIT:** the launcher's window, from RubiconVR, by the same author; its notice is in `launcher/LICENSE-MIT.txt` and goes into the zip.
- **Others**, each with its notice beside it: OpenXR loader (Apache-2.0 or MIT, The Khronos Group), SDL (zlib), PowerShell and Node.js (MIT and their own notices), Python (PSF), NumPy (BSD-3-Clause and its bundled ones), and all
  of [THIRD_PARTY.md](../THIRD_PARTY.md).
- **Credit** stands in the launcher (Help) and the README: Project Tiger and its contributors, who rebuilt the servers, made the native runner and everything this stands on; shadPS4 and its contributors, whose emulator
  that work began with and whose shadNet the servers speak. Upstream's [CREDITS.md](../CREDITS.md) stays as it is.
- **Marks:** no logo, art, sound or type of the game or of Project Tiger. Our sign is drawn from code.

## No Python to install

Three things run on Python today, and none needs the player to have it:

| | Today | In a release |
|---|---|---|
| the start (`d1-native-run.py`) | a developer's tool | **done**: the launcher does it in C++; the Python one stays for scripts and tests |
| small tools of upstream's start (`d1-tower-npcs.py`, `d1-this-pc-scripts.py`) | the release's own `bin/python` | the same |
| the AI players (`lab/crucible-bots`) | any Python with numpy | the release's `bin/python` (3.14, python.org's embeddable package) with NumPy's wheel for it, pinned, and four lines in its `._pth` file that name their folders |

The last one is tried with what is on this PC: with those lines the release's Python runs `people.py`, `friends.py` and loads `matchbots.py`. NumPy's wheel for 3.14 is still to be fetched and pinned; the launcher sees that it is
missing, says so, and starts the game without AI players. Writing half a million characters of bots again in C++ would gain a player nothing.

## The launcher beside its model

The model is the launcher of RubiconVR ("Coral Eyes"). **Real**: works and is tested offline. **Partly**, **Not yet**: as it says.

| There | Here | |
|---|---|---|
| **Home**: one big button with the next step | the same: Browse, Prepare, Play, or what is wrong | Real |
| Install | Not needed: a release is unpacked. *Browse* and *Prepare* take its place at the first start | Real |
| Play: backs up, starts, loads the mod, watches 15 s | *Play*: looks, backs up your Guardian, starts servers, game and AI players, watches to the end | Real with stand-ins; with the real scripts up to a dry run that says READY |
| Four tiles: play mode, controllers, upscaling, size | play mode, AI players, Guardian, resolution | Real |
| Lamps with their buttons | the same | Real |
| "The game is running", grey | the same, and *Stop* | Real |
| **Graphics**: quality cards, upscalers, size, sharpness, edges, spectator | resolution, window, frame rate, in-between pictures, FSR, sharpness, numbers. What the PC shows of VR is on the VR page | Real. The runner has FSR 1 only; no quality levels, no DLSS |
| Your own graphics settings come back after each session | Does not apply: the game's own files are not touched; F10 in the game keeps what you set there | - |
| **Headset**: what is connected, its software, height, sizes | **VR**: the program, the headset when you press *Ask*, the interface's size, the flat screen, the world, what your monitor shows | Real, but for the headset's answer: built, not run |
| **Comfort**: cards, vignette, anchors, turning, blink | turning: smooth with a speed, or in steps of 30 to 90 degrees | Real. No vignette or anchors: the runner has none |
| **Combat**: reload by hand, sword, holsters, weight | the gun aimed with the hand or the head, its red mark, aim help, vibration, gun hand | Real settings. Holsters, a second hand and reloading by hand are being built in the runner; a group *Hands* will take them |
| Experimental things marked with a flask | the same, and a group *To try*: a picture in an eye's shape, both eyes at once, shots from the muzzle | Real; both eyes at once waits for its first time in a headset |
| **Controls**: each headset's buttons, flight sticks | mouse, all keys, gamepad, a Quest's controllers; held against the runner's own tables by a test | Real. Keys are changed in the game (F10); no pictures of controllers, no other headsets, no flight sticks |
| **System**: every check, Recheck, Copy, Repair | the same without Repair | Partly: *Repair* needs releases |
| Uninstall | "There is nothing to uninstall", and the folder | Real |
| **Update**: looks at GitHub when asked, fetches, compares the hash, replaces | a button that opens the releases' page | Not yet: there are no releases |
| DLSS add-on | Does not apply | - |
| **Report**: how the last run ended, one cleaned zip, its contents shown | the same, with the servers' and the AI players' logs | Real |
| Opens on Report after a crash | the same | Real |
| A watcher beside the game | the keeper of the session, which also ends what it started | Real |
| **Help**: logs, backups, about, licences, credits | the same | Real |
| Shortcut in the Start menu; one window at a time; drawn by the processor; 100 to 400 % | one window, drawing, scaling: the same. No shortcut | Partly |
| `--start`, `--dry-run`, `--check`, `--page`, `--shot` | the same, and `--stop`, `--report`, `--home` | Real |

**New here**

| | |
|---|---|
| **Play**: monitor, cinema (flat screen in the headset), stereo; orbit or Tower; the game's language | Real |
| **The servers' state**, on this PC only | Real |
| **AI players**: off, friends, everywhere; skill; how many in a match, on patrol, in the Tower; goals | Real settings; whether they play well is the bots' own matter |
| **Friends list** and crew: who they are, who comes along | Real: read from and written by the bots' own program |
| **Chat**: they write in the game's chat | Not yet: shown, and waits for the merge of `study-talk` |
| **Guardian**: yours, a geared one, a fresh one for one session; backups, going back, starting over | Real; tried with stand-ins, never yet with a real save |
| Which resolution: 4K by itself in a headset when the card has 10 GB or more | Real; the 10 GB are our estimate |

**From upstream's launcher**, what a player needs of it: finding out whether the game is right and preparing it are its scripts, called (`d1-tester-setup.ps1`); so is the start (`Start-D1Session.ps1`). The lab
address needs no setup any more: the runner carries its own private network. Left out on purpose: hosted servers, tester keys, sign-in, the play trace, its bug-report upload, its item manager and mission sandbox.

## What is next

1. The name.
2. NumPy for the release's Python, pinned; then the AI players from the launcher in a real session.
3. The first real session from the button, then stereo from it, then *Prepare* on a PC that has never had Project Tiger.
4. Packing: our list in upstream's release script, with its refusals and tests. Then Update and Repair, as in the model.
5. Whether this project shares Project Tiger's saves and prepared lists on a PC that has both (it does now), or keeps its own.
