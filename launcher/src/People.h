// SPDX-License-Identifier: GPL-2.0-or-later
// The people in your friends list, as the AI players' own program tells them (lab/crucible-bots/bodylab/friends.py json). Who they are is decided
// there; here they are only shown. No Windows code: tests/pages_selftest.cpp.
#pragma once

#include <string>
#include <vector>

#include "kit/Json.h"

namespace app::people {

inline constexpr int kCrewMost = 5;  // people.py CREW

struct Person {
    std::string name, kind, guardian, doing;
    bool crew = false;
    int withYou = 0;
};

inline bool Read(const std::string& text, std::vector<Person>* out) {
    json::Value v;
    std::string error;
    const size_t at = text.find('{');  // a warning of Python's may stand before it
    if (at == std::string::npos || !json::Parse(text.substr(at, text.rfind('}') - at + 1), &v, &error) || !v["friends"].IsArray()) return false;
    out->clear();
    for (const json::Value& f : v["friends"].items) {
        if (f["name"].text.empty()) continue;
        out->push_back({f["name"].text, f["kind"].text, f["guardian"].text, f["doing"].text, f["crew"].IsTrue(), static_cast<int>(f["with_you"].Integer())});
    }
    return true;
}

inline std::wstring Plain(const std::string& text) {
    std::wstring out;
    for (const char c : text) out += c >= ' ' && c < 127 ? static_cast<wchar_t>(c) : L'?';
    return out;
}
// "A sherpa. Exo Titan, male, Defender. 12 times with you."
inline std::wstring Line(const Person& p) {
    std::wstring s = (p.kind == "sweat" ? L"Plays to win. " : p.kind == "sherpa" ? L"Gets everybody through. " : p.kind == "grinder" ? L"Always glad to play along. " : L"Plays for fun. ") + Plain(p.guardian) + L".";
    if (p.withYou > 0) s += L" " + std::to_wstring(p.withYou) + (p.withYou == 1 ? L" time with you." : L" times with you.");
    if (!p.doing.empty()) s += L" Now: " + Plain(p.doing) + L".";
    return s;
}

}  // namespace app::people
