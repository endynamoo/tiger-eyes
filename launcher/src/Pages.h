// SPDX-License-Identifier: GPL-2.0-or-later
// The launcher's pages in the side bar's order, with the real disk and the real Windows behind them. A new page is one line in Pages.cpp.
#pragma once

#include <memory>
#include <vector>

#include "Desk.h"
#include "HomePage.h"
#include "kit/Page.h"

namespace app::ui {

struct Pages {
    std::unique_ptr<Desk> desk;  // outlives them
    std::vector<std::unique_ptr<Page>> all;
    HomePage* home = nullptr;    // one of them
};
Pages MakePages(Host& host);

}  // namespace app::ui
