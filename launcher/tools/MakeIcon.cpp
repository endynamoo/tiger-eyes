// SPDX-License-Identifier: GPL-2.0-or-later
// Draws the program's icon with the launcher's own canvas, while it is built: no picture lies in the repository. A tiger's eye (src/Art.h) on a dark
// ground: the almond with its slit, lit, and the stripes that run towards it. The small sizes leave the stripes' thin ones and the iris' strokes out.
//   make_icon own.ico [preview.png]
#include <windows.h>

#include <objbase.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "Art.h"
#include "kit/Canvas2D.h"

using namespace app::ui;

static void Draw(Canvas& canvas, float px, bool little) {
    const Rect all{0, 0, px, px};
    const Point c = all.Center();
    const float s = px / 100;
    canvas.Fill(all, look::kNight);
    for (const float side : {-1.0f, 1.0f}) {
        canvas.Solid(art::Stripe(c, s, side, -30, 12, 50, little ? 7.0f : 5.0f, 9), look::kAccentDeep);
        canvas.Solid(art::Stripe(c, s, side, 30, 12, 50, little ? 7.0f : 5.0f, -9), look::kAccentDeep);
        if (!little) {
            canvas.Solid(art::Stripe(c, s, side, -43, 4, 40, 2.6f, 6), look::kLineHot);
            canvas.Solid(art::Stripe(c, s, side, 43, 4, 40, 2.6f, -6), look::kLineHot);
        }
    }
    canvas.Solid(art::Almond(c, 45 * s, 25 * s), look::kAccent);
    canvas.Solid(art::Almond(c, (little ? 23.0f : 22.0f) * s, (little ? 9.0f : 7.0f) * s, true), look::kNight);
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2 || FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;
    Canvas2D canvas;
    if (!canvas.Ready()) return std::puts("make_icon: Direct2D is missing"), 1;
    const int sizes[] = {16, 20, 24, 32, 40, 48, 64, 256};
    struct Image {
        int px;
        std::vector<uint8_t> bytes;
    };
    std::vector<Image> images;
    for (const int px : sizes) {
        if (!canvas.Start(px, px, 1.0f, look::kNight)) return 1;
        Draw(canvas, static_cast<float>(px), px <= 32);
        if (!canvas.Finish()) return 1;
        if (px == 256 && argc > 2 && !canvas.Save(argv[2])) return 1;
        // A bitmap as an icon has it: its height counted twice (the mask below it), the lowest line first, then an empty mask: nothing is cut out.
        BITMAPINFOHEADER head{};
        head.biSize = sizeof(head), head.biWidth = px, head.biHeight = px * 2, head.biPlanes = 1, head.biBitCount = 32;
        const auto* from = static_cast<const uint8_t*>(canvas.Pixels());
        const size_t line = static_cast<size_t>(px) * 4, mask = static_cast<size_t>((px + 31) / 32) * 4 * static_cast<size_t>(px);
        Image image{px, {}};
        image.bytes.assign(reinterpret_cast<const uint8_t*>(&head), reinterpret_cast<const uint8_t*>(&head) + sizeof(head));
        for (int y = px - 1; y >= 0; --y) image.bytes.insert(image.bytes.end(), from + static_cast<size_t>(y) * line, from + static_cast<size_t>(y + 1) * line);
        for (size_t i = sizeof(head) + 3; i < image.bytes.size(); i += 4) image.bytes[i] = 0xFF;
        image.bytes.resize(image.bytes.size() + mask, 0);
        images.push_back(std::move(image));
    }
    std::vector<uint8_t> ico;
    const auto put = [&](uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) ico.push_back(static_cast<uint8_t>(v >> (8 * i)));
    };
    put(0, 2), put(1, 2), put(static_cast<uint32_t>(images.size()), 2);
    uint32_t at = 6 + 16 * static_cast<uint32_t>(images.size());
    for (const Image& i : images) {
        put(static_cast<uint32_t>(i.px & 0xFF), 1), put(static_cast<uint32_t>(i.px & 0xFF), 1), put(0, 2), put(1, 2), put(32, 2);
        put(static_cast<uint32_t>(i.bytes.size()), 4), put(at, 4);
        at += static_cast<uint32_t>(i.bytes.size());
    }
    for (const Image& i : images) ico.insert(ico.end(), i.bytes.begin(), i.bytes.end());
    FILE* file = nullptr;
    if (_wfopen_s(&file, argv[1], L"wb") || !file) return 1;
    const bool ok = std::fwrite(ico.data(), 1, ico.size(), file) == ico.size();
    return std::fclose(file) == 0 && ok ? 0 : 1;
}
