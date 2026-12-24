// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// "Report a problem": what the form on GitHub is told, and what can be sent along.
#pragma once

#include <string>

#include "core/phone_link.hpp"

namespace ltnx {

struct ReportFacts {
    std::string version, firmware, atmosphere;
    bool home = false, album = false;  // runs as the HOME menu; or as an applet, with little memory
};
std::string reportForm(const ReportFacts& f);
// The newest of Atmosphere's crash reports, when it is from the last two days. Empty if there is none.
std::string newestCrash(const std::string& sdRoot, int64_t now);
PhoneJob reportJob(const std::string& sdRoot, const ReportFacts& f, std::string log, int64_t now);

}  // namespace ltnx
