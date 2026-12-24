// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/report.hpp"

#include <dirent.h>
#include <sys/stat.h>

#include <utility>

#include "core/steamgrid.hpp"

namespace ltnx {

std::string reportForm(const ReportFacts& f) {
    std::string s = "https://github.com/HolyJoey/HolyLauncher/issues/new?template=problem.yml";
    const auto add = [&](const char* id, const std::string& value) {
        if (!value.empty()) s += std::string("&") + id + "=" + urlEncode(value);
    };
    add("version", f.version);
    add("firmware", f.firmware);
    add("atmosphere", f.atmosphere);
    add("opened", f.home ? "As the HOME menu" : f.album ? "From the homebrew menu in the Album" : "");
    return s;
}

std::string newestCrash(const std::string& sdRoot, int64_t now) {
    const std::string dir = sdRoot + "/atmosphere/crash_reports";
    std::string best;
    int64_t when = now - 2 * int64_t(86400);
    if (DIR* d = opendir(dir.c_str())) {
        while (const dirent* e = readdir(d)) {
            const std::string name = e->d_name;
            std::string path = dir;
            path.append("/").append(name);
            struct stat st {};
            if (!name.ends_with(".log") || stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || int64_t(st.st_mtime) <= when) continue;
            when = int64_t(st.st_mtime), best = path;
        }
        closedir(d);
    }
    return best;
}

PhoneJob reportJob(const std::string& sdRoot, const ReportFacts& f, std::string log, int64_t now) {
    PhoneJob job;
    job.kind = PhoneJob::Kind::Report;
    job.form = reportForm(f);
    if (!log.empty()) job.files.push_back({{}, std::move(log), "holylauncher-log.txt", "HolyLauncher's log"});
    if (std::string crash = newestCrash(sdRoot, now); !crash.empty()) job.files.push_back({std::move(crash), {}, "crash-report.txt", "the newest crash report"});
    return job;
}

}  // namespace ltnx
