// SPDX-License-Identifier: MIT
// Copyright (c) 2026 endynamoo. From RubiconVR (https://github.com/endynamoo/rubiconvr), tests at 2f44cb2; what is changed here is under the same licence (../LICENSE-MIT.txt).
// A window that is none, for the tests: it keeps what a page asks for.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "kit/Page.h"

namespace app::ui {

struct FakeHost : Host {
    std::vector<std::function<void()>> works, dones;  // not run until the test says so
    std::wstring said, went, kept, opened;
    std::vector<Question> asked;
    Places places{L"X:\\launcher\\", L"X:\\game\\", L"X:\\data\\"};
    std::wstring pick;                                // what the folder dialog answers
    bool picture = false, running = false;
    void Redraw() override {}
    void Work(std::function<void()> work, std::function<void()> done) override { works.push_back(work), dones.push_back(done); }
    void Finish() {  // all that is waiting, and what that asks for in turn
        while (done_ < works.size()) {
            const std::function<void()> work = works[done_], done = dones[done_];  // copies: the lists may grow meanwhile
            ++done_, work();
            if (done) done();
        }
    }
    size_t Waiting() const { return works.size() - done_; }
    void Ask(Question q) override { asked.push_back(q); }
    void Say(std::wstring line) override { said = line; }
    void Go(std::wstring_view page) override { went = page; }
    void Close() override {}
    void KeepOpen(std::wstring why) override { kept = why; }
    const Places& Where() const override { return places; }
    void FindAgain() override {}
    bool GameRunning() override { return running; }
    bool Open(const std::wstring& what) override { return opened = what, true; }
    bool Copy(const std::wstring&) override { return true; }
    std::wstring PickFolder(const std::wstring&) override { return pick; }
    void Log(const std::string&) override {}
    bool Picture() const override { return picture; }

private:
    size_t done_ = 0;
};

}  // namespace app::ui
