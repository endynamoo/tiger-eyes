// SPDX-License-Identifier: MIT
// Copyright (c) 2026 endynamoo. From RubiconVR (https://github.com/endynamoo/rubiconvr), tests at 2f44cb2; what is changed here is under the same licence (../LICENSE-MIT.txt).
// The canvas that really draws (src/kit/Canvas2D.cpp): colours and hairlines on whole pixels at three scales, and a text that measures as wide as it
// draws. In memory; needs no window. Run:
//   build\bin\canvas_selftest.exe
#include <windows.h>

#include <objbase.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "kit/Canvas2D.h"

using namespace app::ui;

namespace {
int g_failures = 0;
void Check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}
std::vector<uint32_t> Pixels(const Canvas2D& canvas, int w, int h) {
    std::vector<uint32_t> out(static_cast<size_t>(w) * h);
    if (canvas.Pixels()) std::memcpy(out.data(), canvas.Pixels(), out.size() * 4);
    return out;
}
}  // namespace

int main() {
    Check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)), "COM");
    Canvas2D canvas;
    Check(canvas.Ready(), "Direct2D and DirectWrite are there");

    for (const int percent : {100, 150, 200}) {
        const float scale = static_cast<float>(percent) / 100;
        const int w = 100 * percent / 100, h = 40 * percent / 100, line = percent < 150 ? 1 : 2;
        canvas.Start(w, h, scale, look::kGround);
        canvas.Fill({10, 10, 80, look::kHair}, look::kAccent);
        canvas.Finish();
        const std::vector<uint32_t> px = Pixels(canvas, w, h);
        int lit = 0, other = 0;
        for (int y = 0; y < h; ++y) {
            const uint32_t p = px[static_cast<size_t>(y) * w + w / 2] & 0xFFFFFF;
            (p == 0xB9E04A ? lit : p == 0x111513 ? other : g_failures) += 1;
        }
        std::printf("      %d %%: a hairline is %d pixel(s)\n", percent, lit);
        Check((lit == 1 || lit == line) && lit + other == h, "a hairline is sharp, in exactly its colour");
    }

    const Size word = canvas.Measure(L"Install", Type::Hero);
    canvas.Start(300, 60, 1, look::kNight);
    canvas.Text(L"Install", Type::Hero, {20, 10, word.w, word.h}, look::kText, Align::Left, false);
    canvas.Finish();
    int first = 300, last = 0;
    const std::vector<uint32_t> text = Pixels(canvas, 300, 60);
    for (int y = 0; y < 60; ++y) {
        for (int x = 0; x < 300; ++x) {
            if ((text[static_cast<size_t>(y) * 300 + x] & 0xFF) > 0x80) first = std::min(first, x), last = std::max(last, x);
        }
    }
    Check(first >= 19 && last <= 21 + static_cast<int>(word.w) && last - first > word.w * 0.8f, "a text is as wide as it was measured");

    std::printf(g_failures ? "%d FAILED\n" : "all passed\n", g_failures);
    return g_failures ? 1 : 0;
}
