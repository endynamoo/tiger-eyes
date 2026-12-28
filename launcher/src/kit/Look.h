// SPDX-License-Identifier: MIT
// Copyright (c) 2026 endynamoo. From RubiconVR (https://github.com/endynamoo/rubiconvr), src/launcher at 2f44cb2; what is changed here is under the same licence (../../LICENSE-MIT.txt).
#pragma once

// The launcher's look as tokens (README.md says why): colours, type, spacing, lines. An instrument in the dark: green-black, thin lines, one accent.
// Every size is in units of 1/96 inch; the canvas turns them into pixels, so no page ever multiplies by the screen's scale itself. No Windows code.

#include <cstdint>

namespace app::ui {

struct Color {
    float r = 0, g = 0, b = 0, a = 1;
};

constexpr Color Hex(uint32_t rgb, float alpha = 1.0f) {
    return {static_cast<float>((rgb >> 16) & 0xFF) / 255.0f, static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
            static_cast<float>(rgb & 0xFF) / 255.0f, alpha};
}

namespace look {

// --- Colours. The accent is the only one, and it means "this is lit" or "do this next". It is the light a cat's eye throws back at night: a
// yellow green, far from the model's own accent. Never a sign that all is well: what is fine is white and quiet. ------------------------------
constexpr Color kNight = Hex(0x0A0D0C);       // the side bar, the wells of sliders and boxes of text
constexpr Color kGround = Hex(0x111513);      // a page
constexpr Color kPanel = Hex(0x1A1F1C);       // a card
constexpr Color kPanelHot = Hex(0x242A27);    // a card or row under the pointer
constexpr Color kLine = Hex(0x343C38);        // rules and frames
constexpr Color kLineSoft = Hex(0x242A27);    // between the rows of a list
constexpr Color kLineHot = Hex(0x717D77);     // a button's frame; a frame under the pointer
constexpr Color kText = Hex(0xEAF0EC);        // what is read first
constexpr Color kDim = Hex(0x97A39D);         // what explains it
constexpr Color kFaint = Hex(0x65706A);       // what is switched off
constexpr Color kAccent = Hex(0xB9E04A);
constexpr Color kAccentHot = Hex(0xD0F07A);
constexpr Color kAccentDeep = Hex(0x93B92C);  // pressed
constexpr Color kOnAccent = Hex(0x10140A);    // words on the accent

// --- Space: multiples of 4. -----------------------------------------------------------------------------------
constexpr float kGap = 8;        // between things that belong together
constexpr float kGapWide = 16;   // between buttons, between cards
constexpr float kSection = 28;   // above a heading
constexpr float kMargin = 40;    // a page's sides
constexpr float kTop = 34;       // a page's top
constexpr float kSideBar = 196;  // the bar with the pages' names
constexpr float kWindowW = 1000, kWindowH = 752;       // at the first start; Home fits without scrolling
constexpr float kWindowMinW = 720, kWindowMinH = 480;  // the least the player can make it
constexpr float kPageMax = 760;  // a page's text and rows are never wider than this

// --- Lines. ----------------------------------------------------------------------------------------------------
constexpr float kHair = 1;    // rules and frames
constexpr float kMark = 2;    // what is chosen, where the keyboard is
constexpr float kHeavy = 3;   // the lit page in the side bar

// --- Things to press. -------------------------------------------------------------------------------------------
constexpr float kButtonH = 36, kButtonMin = 104, kButtonPad = 20;
constexpr float kRowH = 48;       // a setting without a hint
constexpr float kScrollBar = 6;

}  // namespace look
}  // namespace app::ui
