// SPDX-License-Identifier: GPL-2.0-or-later
#include "Pages.h"

#include "Facts.h"
#include "Headset.h"
#include "OtherPages.h"
#include "Report.h"
#include "Session.h"
#include "SettingsPages.h"
#include "Win.h"
#include "name.h"

namespace app::ui {
namespace {

// The bots' own programs, asked for one thing. Their files go where they always do; `words`: what stands behind the program's name.
bool AskBots(const std::string& ini, const char* program, const std::vector<std::string>& words, std::string* said) {
    const facts::Where where = facts::FromIni(ini);
    plan::Words line = {where.at.Python(), where.at.Bots() + "\\bodylab\\" + program};
    line.insert(line.end(), words.begin(), words.end());
    plan::Pairs env = plan::Environment(win::Environment(), where.at, {});
    if (const runlog::State last = session::Read(); last.on && !last.run.empty()) {  // then they say what they do just now
        plan::Put(&env, "D1_RUN_STAGING", win::Utf8(last.run.substr(0, last.run.rfind(L"\\full-game\\"))));
        plan::Put(&env, "D1_SHAD_LOG", where.at.Log());
    }
    plan::Put(&env, "PYTHONIOENCODING", "utf-8");
    const win::Said answer = win::Ask(line, env, win::Wide(where.at.Bots()) + L"\\bodylab", 60000);
    if (!answer.done || answer.code) win::Log("players: %s: %s", program, answer.started ? answer.text.substr(0, 1500).c_str() : "could not be started");
    *said = answer.text;
    return answer.done && answer.code == 0;
}

// The game's folder in what somebody picked: that folder, or the one folder in it that has the game. Beside a game its update may lie.
std::wstring GameIn(const std::wstring& picked) {
    const std::wstring folder = win::WithSlash(picked);
    if (win::Exists(folder + L"eboot.bin")) return win::NoSlash(folder);
    std::vector<std::wstring> found;
    for (const std::wstring& name : win::Folders(folder)) {
        const bool update = name.size() > 7 && _wcsicmp(name.c_str() + name.size() - 7, L"-UPDATE") == 0;
        if (!update && win::Exists(folder + name + L"\\eboot.bin")) found.push_back(folder + name);
    }
    return found.size() == 1 ? found[0] : std::wstring();
}

Ways RealWays() {
    Ways w;
    w.readIni = [] { return facts::ReadIni(); };
    w.changeIni = [](const std::function<std::string(std::string)>& f) {
        const std::wstring path = facts::IniPath();
        const std::string was = win::ReadText(path);
        if (was.empty() && win::Exists(path)) {  // there, but not to be read: not written over
            WIN32_FILE_ATTRIBUTE_DATA info{};
            if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info) || info.nFileSizeLow || info.nFileSizeHigh) return false;
        }
        const std::string now = f(was);
        return now == was || win::WriteWhole(path, now);
    };
    w.quick = [](const std::string& ini, checks::Facts* f) { facts::Quick(facts::FromIni(ini), ini, f); };
    w.script = [](const std::string& ini, checks::Facts* f) { return facts::Script(facts::FromIni(ini), f); };
    w.prepare = [](const std::string& ini) { return facts::Prepare(facts::FromIni(ini)); };
    w.headset = [](const std::string& ini) { return headset::Ask(facts::FromIni(ini).Loader(), 25000); };
    w.session = [] { return session::Read(); };
    w.begin = [] { return session::Begin(); };
    w.stop = [] { return session::Stop(); };
    w.gameIn = GameIn;
    w.friends = [](const std::string& ini, std::vector<people::Person>* out) {
        std::string said;
        return AskBots(ini, "friends.py", {"json"}, &said) && people::Read(said, out);
    };
    w.crew = [](const std::string& ini, const std::vector<std::string>& names) {
        std::vector<std::string> words = {"crew"};
        if (names.empty()) words.push_back("none");
        words.insert(words.end(), names.begin(), names.end());
        std::string said;
        return AskBots(ini, "people.py", words, &said);
    };
    w.backups = [] {
        std::vector<std::wstring> names;
        for (const session::Backup& b : session::Backups()) names.push_back(b.name);
        return names;
    };
    w.putBack = [](const std::string& ini, const std::wstring& name) { return session::PutBack(facts::FromIni(ini), name); };
    w.startOver = [](const std::string& ini) { return session::StartOver(facts::FromIni(ini)); };
    return w;
}

}  // namespace

Pages MakePages(Host& host) {
    Pages pages;
    pages.desk = std::make_unique<Desk>(host, host.Picture() ? Ways{} : RealWays());
    Desk& desk = *pages.desk;
    if (host.Picture()) desk.facts = ExampleFacts();
    const std::wstring version = std::wstring(own::kStage) + L"  \u00B7  " + own::kVersion + (*own::kCommit ? L"  \u00B7  " + std::wstring(own::kCommit) : L"");
    auto home = std::make_unique<HomePage>(host, desk, own::kName, version);
    pages.home = home.get();
    pages.all.push_back(std::move(home));
    pages.all.push_back(std::make_unique<PlayPage>(host, desk));
    pages.all.push_back(std::make_unique<PlayersPage>(host, desk));
    pages.all.push_back(std::make_unique<VrPage>(host, desk));
    pages.all.push_back(std::make_unique<GraphicsPage>(host, desk));
    pages.all.push_back(std::make_unique<ControlsPage>(host, desk));
    pages.all.push_back(std::make_unique<GuardianPage>(host, desk));
    pages.all.push_back(std::make_unique<SystemPage>(host, desk, [] {
        std::wstring text;
        for (const auto& [name, value] : facts::Collect()) text += name + L": " + value + L"\n";
        return text;
    }));
    pages.all.push_back(std::make_unique<UpdatePage>(host));
    pages.all.push_back(std::make_unique<ReportPage>(host, desk, [] { return report::Make(facts::FromIni(facts::ReadIni()), session::Read().run, facts::Collect()); }));
    pages.all.push_back(std::make_unique<HelpPage>(host));
    return pages;
}

}  // namespace app::ui
