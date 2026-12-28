// SPDX-License-Identifier: GPL-2.0-or-later
// What the game's log says about a run, and how it is told (src/RunLog.h). Run: build\bin\runlog_selftest.exe
//      build\bin\runlog_selftest.exe --marks     the texts it looks for, for tests/test_own_launcher.py
#include <cstring>

#include "RunLog.h"
#include "check.h"

using namespace app;
using runlog::End;

namespace {

const std::string kGood =
    "D1 contained network: 10.77.0.2 -> 127.77.0.2\n[vk] a card: Vulkan ready, window 1920x1080 UNORM, mailbox present\n[shadnet] signed in as D1Guardian (user 1, 0 friends, 0 online)\n"
    "[vk] first frame drawn by the renderer is on screen\nEntering state 'bootflow:start' for player 0\nEntering state 'setup:orbit' for player 0\n"
    "[rate] last 10 s: 59.8 frames/s, the engine at 60 ticks/s took 60.0 a second, game time 1.00x real (0 s slower than real)\n"
    "[rate] last 10 s: 41.2 frames/s, the engine at 60 ticks/s took 60.0 a second, game time 1.00x real (0 s slower than real)\n";

runlog::Reader Read(const std::string& text, size_t piece = 0) {
    runlog::Reader r;
    for (size_t at = 0; at < text.size(); at += piece ? piece : text.size()) r.Take(std::string_view(text).substr(at, piece ? piece : text.size()));
    r.End();
    return r;
}
std::string Plain(const std::wstring& text) {
    std::string out;
    for (const wchar_t c : text) out += c < 128 ? static_cast<char>(c) : '?';
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--marks") == 0) {
        for (const runlog::Mark& m : runlog::kMarks) std::printf("mark\t%s\t%s\t%s\n", m.name, m.has[0], m.has[1] ? m.has[1] : "");
        for (const runlog::Trouble& t : runlog::kTroubles) std::printf("trouble\t%s\t%s\t\n", t.name, t.has);
        return 0;
    }
    const runlog::Reader good = Read(kGood);
    Check(good.reached[runlog::kNetwork] && good.reached[runlog::kGraphics] && good.reached[runlog::kServers] && good.reached[runlog::kPicture] && good.reached[runlog::kTitle] && good.reached[runlog::kOrbit] &&
              !good.reached[runlog::kHeadset] && good.last == runlog::kOrbit && good.trouble.empty(),
          "a good run, to orbit");
    Check(good.readings == 2 && good.slowest == 41.2 && good.Average() == 50.5, "its frame rate");
    bool same = true;
    for (const size_t piece : {1, 7, 100}) {
        const runlog::Reader r = Read(kGood, piece);
        same = same && r.last == good.last && r.readings == 2 && r.reached[runlog::kTitle];
    }
    Check(same, "the same, wherever the log is cut while it grows");
    Check(!Read("[auto] waits for [vk] first frame drawn by the renderer is on screen\n").reached[runlog::kPicture], "a script's own lines do not count");
    const runlog::Reader vr = Read(kGood + "[xr] the headset is showing the game\n[xr] the game is in stereo in the headset\n");
    Check(vr.reached[runlog::kHeadset] && vr.reached[runlog::kStereoSeen] && runlog::Note(vr, 2).empty(), "stereo in a headset");
    const runlog::Reader none = Read(kGood + "[xr] no VR: no headset is connected. Connect it first, then start the game\n");
    Is(Plain(runlog::Note(none, 1)), "The game ran on your monitor: no headset is connected. Connect it first, then start the game.", "no headset: said, with the reason");
    Check(runlog::Note(none, 0).empty() && runlog::Note(good, 1).empty(), "and not to somebody who did not ask for one");
    Check(!runlog::Note(Read(kGood + "[xr] the headset is showing the game\n[vr] no stereo: x\n"), 2).empty(), "a headset without 3D: said too");
    const runlog::Reader turns = Read(kGood + "[vr] D1_VR=3 is not possible here (no multiview): the eyes take turns, as with D1_VR=2\n[xr] the headset is showing the game\n[xr] the game is in stereo in the headset\n");
    Check(Plain(runlog::Note(turns, 2)).find("took turns") != std::string::npos && turns.trouble.empty(), "a card that cannot draw both eyes at once: said, and no trouble");
    const runlog::Reader world = Read("Entering state 'activity:in_world' for player 0\n");
    Check(world.inWorld && !Read("Entering state 'activity:in_world' for player 0\nEntering state 'setup:orbit' for player 0\n").inWorld, "in an activity, and back");

    // --- How it ended
    runlog::Facts f;
    f.refusal = "Refusing: server ports already in use: 0.0.0.0:80 (x.exe).";
    Check(runlog::Judge(f, {}) == End::Refused && Plain(runlog::Says(End::Refused, f, {})) == "Another program uses the addresses the servers need. The System page names it.", "the start said no: why, in plain words");
    f = {}, f.started = f.ended = f.haveCode = true, f.ranMs = 12 * 60000;
    Check(runlog::Judge(f, good) == End::Closed && !runlog::Bad(End::Closed) && Plain(runlog::Says(End::Closed, f, good)) == "The game closed normally after 12 minutes.", "closed");
    f.code = 0xC0000005u;
    Check(runlog::Judge(f, good) == End::Crashed && runlog::Bad(End::Crashed), "crashed");
    Is(Plain(runlog::Says(End::Crashed, f, Read(kGood + "[vk] the graphics card stopped responding\n"))), "The game crashed after 12 minutes. The graphics card stopped answering.", "... with the graphics card");
    Check(runlog::Judge(f, {}) == End::NoPicture, "gone before its first picture");
    f.asked = true;
    Check(runlog::Judge(f, good) == End::Stopped && !runlog::Bad(End::Stopped), "ended because the player asked: nothing is wrong");
    f = {}, f.started = true;
    Check(runlog::Judge(f, good) == End::Lost && runlog::Bad(End::Lost), "nobody wrote its end: it broke off, whatever the log looks like");
    f = {}, f.started = f.ended = true, f.refusal = "Refusing: the emulator did not confirm the contained network (none in 60 s); it was stopped";
    Check(runlog::Judge(f, {}) == End::Refused && Plain(runlog::WhyNot(f.refusal)).find("private network") != std::string::npos, "never came up on its network");
    bool plain = true;
    for (const char* no : {"D1_GAME is not set", "MISSING node", "anything else", "the emulator did not start", ""}) {
        const std::string said = Plain(runlog::WhyNot(no));
        plain = plain && !said.empty() && said.find("emulator") == std::string::npos && said.find("D1_") == std::string::npos;
    }
    Check(plain, "no reason names what the player cannot know");

    // --- The record
    runlog::Record r;
    r.Set("says", "one\r\nend: x"), r.Set("end", "closed");
    const runlog::Record back = runlog::Parse(r.Text());
    Check(back.Get("end") == "closed" && back.Get("says") == "one  end: x" && back.Get("none").empty(), "a record comes back, and no value breaks out of its line");
    Check(runlog::Parse("something else\nend: closed\n").values.empty(), "another file is none");
    return Done();
}
