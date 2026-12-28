// SPDX-License-Identifier: GPL-2.0-or-later
// The launcher's drawings: thin lines from code, nothing of the game and no mark of anybody's (README.md). The sign is a tiger's eye: the slit of a cat's
// pupil in an almond, and three stripes at each side that run towards it. It is ours, for Home, the icon (tools/MakeIcon.cpp) and nothing else.
// The way of drawing, and the icons for Home, Graphics, VR, System, Update, Report and Help, are RubiconVR's (MIT, same author, ../LICENSE-MIT.txt), src/launcher/Art.h.
#pragma once

#include <algorithm>
#include <cmath>
#include <string_view>

#include "kit/Kit.h"

namespace app::ui::art {

// The icons of the side bar, on a grid of 24.
inline const char* PageIcon(std::wstring_view page) {
    if (page == L"Home") return "M2.5 12 C7 5.5 17 5.5 21.5 12 C17 18.5 7 18.5 2.5 12 Z M12 7.6 C13.8 10 13.8 14 12 16.4 C10.2 14 10.2 10 12 7.6 Z";
    if (page == L"Play") return "M7 4.5 L19 12 L7 19.5 Z";
    if (page == L"Players") return "O8.5 8 3.3 M2.5 19.5 C3 12.8 14 12.8 14.5 19.5 O16.8 9 2.6 M16.2 14 C19.4 13.6 21.2 15.6 21.5 19.5";
    if (page == L"VR") return "M3 8 L21 8 L21 17 L15.5 17 C14.5 14.6 9.5 14.6 8.5 17 L3 17 Z M6 8 C7 4.6 17 4.6 18 8";
    if (page == L"Graphics") return "M3 5 L21 5 L21 16.5 L3 16.5 Z M8.5 20 L15.5 20 M12 16.5 L12 20 M6 13.5 L10 9.5 L13 12.5 L15 10.5 L18 13.5";
    if (page == L"Controls") return "M7 7 L17 7 C21 7 22.5 18 19.5 18 C17.5 18 17 15 15.5 15 L8.5 15 C7 15 6.5 18 4.5 18 C1.5 18 3 7 7 7 Z M8 9.5 L8 12.5 M6.5 11 L9.5 11 O16 11 1.1";
    if (page == L"Guardian") return "M12 3 L19.5 6 C19.5 13 17 18 12 21 C7 18 4.5 13 4.5 6 Z M12 7.5 L12 16 M8.5 11 L15.5 11";
    if (page == L"System") return "M4 5 L20 5 L20 10 L4 10 Z M4 14 L20 14 L20 19 L4 19 Z M7 7.5 L8 7.5 M7 16.5 L8 16.5 M12 7.5 L17 7.5 M12 16.5 L17 16.5";
    if (page == L"Update") return "M12 3 L12 15 M7 10.5 L12 15.5 L17 10.5 M4 20 L20 20";
    if (page == L"Report") return "M5.5 3 L14.5 3 L18.5 7 L18.5 21 L5.5 21 Z M12 9 L12 14.5 M12 17.4 L12 17.8";
    if (page == L"Help") return "O12 12 9 M9.2 9.4 C9.4 5.8 15 6 14.7 9.6 C14.5 11.6 12 11.8 12 14 M12 17 L12 17.4";
    return "M5 12 L19 12";
}

inline void Icon(Canvas& canvas, std::wstring_view page, const Rect& box, Color color) {
    canvas.Outline(FitShape(MakeShape(PageIcon(page)), {24, 24}, box), color, 1.35f);
}

// A stripe: broad in its middle, running out into two points; it bends towards the eye. On a grid of 100, side -1 or 1.
inline Shape Stripe(Point c, float s, float side, float y, float from, float to, float thick, float bend) {
    const auto at = [&](float x, float dy) { return Point{c.x + side * x * s, c.y + (y + dy) * s}; };
    Shape shape(4);
    const float third = (to - from) / 3;
    shape[0].p = at(from, bend);
    shape[1].kind = Step::Curve, shape[1].a = at(from + third, bend * 0.4f - thick), shape[1].b = at(to - third, -thick), shape[1].p = at(to, 0);
    shape[2].kind = Step::Curve, shape[2].a = at(to - third, thick * 0.7f), shape[2].b = at(from + third, bend * 0.4f + thick), shape[2].p = shape[0].p;
    shape[3].kind = Step::Close;
    return shape;
}
// Two curves from (-w, 0) to (w, 0), h high each way, or upright.
inline Shape Almond(Point c, float w, float h, bool upright = false) {
    const auto at = [&](float along, float across) { return upright ? Point{c.x + across, c.y + along} : Point{c.x + along, c.y + across}; };
    const float lid = h * 4 / 3;  // the curve's handles: a lid is 3/4 of it high
    Shape shape(4);
    shape[0].p = at(-w, 0);
    shape[1].kind = Step::Curve, shape[1].a = at(-w * 0.45f, -lid), shape[1].b = at(w * 0.45f, -lid), shape[1].p = at(w, 0);
    shape[2].kind = Step::Curve, shape[2].a = at(w * 0.45f, lid), shape[2].b = at(-w * 0.45f, lid), shape[2].p = shape[0].p;
    shape[3].kind = Step::Close;
    return shape;
}

// The large eye of Home. `open` 0 (shut) to 1: it opens as things get ready. `lit`: you can play.
inline void Eye(Canvas& canvas, const Rect& box, float open, bool lit) {
    const float s = std::min(box.w, box.h) / 100;
    const Point c = box.Center();
    open = std::clamp(open, 0.0f, 1.0f);
    for (const float side : {-1.0f, 1.0f}) {
        canvas.Solid(Stripe(c, s, side, -21, 21, 47, 3.0f, 7), look::kLine);
        canvas.Solid(Stripe(c, s, side, 0, 37, 49, 2.2f, 0), look::kLine);
        canvas.Solid(Stripe(c, s, side, 21, 21, 47, 3.0f, -7), look::kLine);
        canvas.Outline(Stripe(c, s, side, -34, 10, 34, 1.7f, 5), look::kLine, 1);
        canvas.Outline(Stripe(c, s, side, 34, 10, 34, 1.7f, -5), look::kLine, 1);
    }
    const float lid = 1.6f + 18.4f * open;
    const Shape almond = Almond(c, 34 * s, lid * s);
    canvas.Solid(almond, look::kGround);
    if (lid > 6) {
        const Color iris = lit ? look::kAccent : look::kLineHot;
        const float r = std::min(17.0f, lid - 2.0f);
        for (int i = 0; i < 36; ++i) {  // the iris: short strokes that leave the slit free
            const float turn = 6.2831853f * (static_cast<float>(i) + 0.5f) / 36, x = std::cos(turn), y = std::sin(turn);
            const float in = i % 3 ? 0.70f : 0.56f;
            canvas.Line({c.x + x * r * in * s, c.y + y * r * in * s}, {c.x + x * r * 0.9f * s, c.y + y * r * 0.9f * s}, iris, i % 3 ? 1.0f : 1.6f);
        }
        Shape ring(1);
        ring[0].kind = Step::Circle, ring[0].p = c, ring[0].r = r * s;
        canvas.Outline(ring, iris, 1.6f);
        canvas.Solid(Almond(c, r * 0.80f * s, (lit ? 2.7f : 4.4f) * s, true), iris);  // the slit: narrow in the light
    }
    canvas.Outline(almond, lit ? look::kText : look::kLineHot, 1.6f);
}

}  // namespace app::ui::art
