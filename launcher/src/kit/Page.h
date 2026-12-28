// SPDX-License-Identifier: MIT
// Copyright (c) 2026 endynamoo. From RubiconVR (https://github.com/endynamoo/rubiconvr), src/launcher at 2f44cb2; what is changed here is under the same licence (../../LICENSE-MIT.txt).
#pragma once

// The seam between the launcher's window (Shell.cpp) and its pages: what a page is, and what it may ask of the window.
// A page draws and answers with the kit (Kit.h) and never sees a window handle, a pixel or a message. No Windows code
// here, so pages can be tested without a window.
//
// A page lives in a file pair of its own and is made by one function, which the shell's list calls (Pages.cpp):
//     std::unique_ptr<app::ui::Page> app::ui::MakeGraphicsPage(app::ui::Host& host);

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "kit/Kit.h"

namespace app::ui {

// A question in the middle of the window; everything under it waits. One word on each button.
struct Question {
    std::wstring title, text;
    std::wstring yes = L"Yes";        // the accent one
    std::wstring no = L"Cancel";      // also Escape. Empty: only `yes`
    std::function<void()> then;       // after `yes`
    std::wstring paper;               // small print under the text, in a box of its own that scrolls: terms. Empty: none
};

// One thing the start needs or the player should know: a lamp on Home, a row on the System page.
struct Finding {
    Level level = Level::Wait;
    std::wstring name;                // "Game", "Headset"
    std::wstring text;                // one short sentence: what is so, or what is missing
    std::wstring fix;                 // the button's one word; empty: none
    std::function<void()> mend;       // what the button does
    bool stops = false;               // Play cannot work until this is mended
};

// What a button does. One word; an empty word: no button.
struct Action {
    std::wstring word;
    std::function<void()> press;
};

// Where the player stands, from "no game chosen" to "ready": Home is one big button and one sentence, and both come from here (Flow.h).
//
//   stage         the big button   the sentence under it, for example
//   Looking       Play, grey       Looking.
//   NoGame        Browse           Choose the folder your game is in.
//   NotPrepared   Prepare          Your copy has to be read once.
//   Preparing     Prepare, grey    Reading your game.                 (with `part`, how far it is)
//   Ready         Play             Ready.
//   GameRunning   Play, grey       The game is running.               (`second`: Stop)
//   Wrong         Browse, Recheck  A file of the servers is missing.  (what mends it is the big button)
enum class Stage { Looking, NoGame, NotPrepared, Preparing, Ready, GameRunning, Wrong };
struct Stand {
    Stage stage = Stage::Looking;
    std::wstring line;               // the one plain sentence
    float part = -1;                 // Preparing: 0 to 1; below 0: no telling
    Action big;                      // the word "Play" without a `press`: Home starts the game
    Action second;                   // beside the sentence, small; empty: none
    std::vector<Finding> findings;   // each thing looked at; Home shows one lamp each
    bool SetUp() const { return stage == Stage::Ready || stage == Stage::GameRunning || stage == Stage::Wrong; }
};

struct Places {
    std::wstring launcher;  // the launcher's own folder
    std::wstring game;      // the folder the player chose; empty: none
    std::wstring data;      // the launcher's folder in %LOCALAPPDATA% (or --home)
};                          // each ends in a backslash

// What a page may ask of the window. Everything is called on the window's thread, but Redraw(), which any may call.
struct Host {
    virtual ~Host() = default;

    // Draw again soon.
    virtual void Redraw() = 0;
    // Runs `job` on a thread of its own and then `done` on the window's thread. The window stays alive meanwhile.
    virtual void Work(std::function<void()> job, std::function<void()> done = {}) = 0;
    virtual void Ask(Question question) = 0;
    // A line at the window's bottom for some seconds: "Saved.", "Copied."
    virtual void Say(std::wstring line) = 0;
    // To another page, by its name.
    virtual void Go(std::wstring_view page) = 0;
    virtual void Close() = 0;
    // While `why` is not empty the window does not close but says it ("The files are being replaced."). Empty: it may again.
    virtual void KeepOpen(std::wstring why) = 0;

    virtual const Places& Where() const = 0;
    virtual void FindAgain() = 0;                         // the game's folder, after launcher.ini's game_dir was written
    virtual bool GameRunning() = 0;                       // a session of ours is on: one small file, so not in Show()
    virtual bool Open(const std::wstring& what) = 0;      // a folder, a file or an https:// address
    virtual bool Copy(const std::wstring& text) = 0;      // to the clipboard
    virtual std::wstring PickFolder(const std::wstring& title) = 0;  // empty: the player left it
    virtual void Log(const std::string& line) = 0;        // launcher.log

    // True while --shot draws the page into a picture: show good example values, read, write and start nothing.
    virtual bool Picture() const = 0;
};

struct Page {
    virtual ~Page() = default;

    // One word: the side bar shows it and `--shot <name>` finds it.
    virtual const wchar_t* Name() const = 0;

    // Everything on the page, top to bottom (Kit.h). Called for each event and each drawing; it scrolls by itself.
    virtual void Show(Kit& kit) = 0;

    // The page comes into view, or the player leaves it (another page, Play, the window closes): read, save.
    virtual void Open() {}
    virtual void Leave() {}

    // About 10 times a second while the page is in view. True: draw again.
    virtual bool Tick() { return false; }

    // An accent point beside the page's name in the side bar: something there wants the player (an update).
    virtual bool Calls() const { return false; }

    // For `--shot <name>.<example>`: made-up values of this name are shown from now on. False: there are none.
    virtual bool Example(std::wstring_view) { return false; }
};

}  // namespace app::ui
