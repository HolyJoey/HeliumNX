// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/installer.hpp"
#include "core/i18n.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

#include "core/log.hpp"
#include "core/text.hpp"

namespace ltnx {
namespace {

constexpr size_t kBlock = 1024 * 1024, kBlocks = 4, kMaxItems = 200;
constexpr const char* kStopped = "Stopped. Nothing of it was kept.";

std::string endingOf(const std::string& name) {
    const size_t dot = name.rfind('.');
    return dot == std::string::npos ? "" : lower(std::string_view(name).substr(dot + 1));
}

}  // namespace

void Installer::start(OpenSink open, std::function<void()> threadSetup) {
    stop();
    open_ = std::move(open), setup_ = std::move(threadSetup);
    {
        const std::lock_guard lock(mutex_);
        items_.clear();
    }
    stopped_ = false;
    ++changes_;
}

void Installer::stop() {
    const std::lock_guard lock(mutex_);
    stopped_ = true;
    changed_.notify_all();
}

std::vector<InstallItem> Installer::items() const {
    const std::lock_guard lock(mutex_);
    return items_;
}

// The file that is coming in is always the last one.
void Installer::change(const std::function<void(InstallItem&)>& f) {
    const std::lock_guard lock(mutex_);
    if (!items_.empty()) f(items_.back());
    ++changes_;
}

void Installer::refuse(const std::string& name, const std::string& why) {
    const std::lock_guard lock(mutex_);
    if (busy_) return;  // the list ends with the one that is coming in
    if (items_.size() >= kMaxItems) items_.erase(items_.begin());
    items_.push_back({name, why, InstallItem::State::Failed, 0, 0});
    ++changes_;
}

bool Installer::accepts(const std::string& name, uint64_t size, std::string& error) {
    if (stopped_) return error = tr(kStopped), false;
    const std::string kind = endingOf(name);
    if (kind == "xci" || kind == "xcz") {
        error = tr("Game card images cannot be installed. Dump the card as an NSP.");
        refuse(name, error);
        return false;
    }
    if ((kind != "nsp" && kind != "nsz") || name.starts_with("._")) return error = tr("Only NSP and NSZ files can be installed."), false;
    if (busy_) return error = tr("Another file is being installed."), false;
    if (size > free_ && free_) {
        error = tr("There is not enough space for it.");
        refuse(name, error);
        return false;
    }
    return true;
}

bool Installer::begin(const std::string& name, uint64_t size, std::string& error) {
    if (!accepts(name, size, error)) return false;
    if (busy_.exchange(true)) return error = tr("Another file is being installed."), false;
    std::unique_ptr<nsp::Sink> sink = open_(error);
    if (!sink) {
        busy_ = false;
        refuse(name, error);
        return false;
    }
    {
        const std::lock_guard lock(mutex_);
        full_.clear(), empty_.clear();
        for (size_t i = 0; i < kBlocks; ++i) {
            empty_.emplace_back();
            empty_.back().reserve(kBlock);
        }
        ended_ = complete_ = failed_ = false;
        if (items_.size() >= kMaxItems) items_.erase(items_.begin());
        items_.push_back({name, {}, InstallItem::State::Receiving, 0, size});
        ++changes_;
    }
    current_ = {};
    LOG("install: %s", name.c_str());
    worker_ = std::thread([this, s = std::move(sink)]() mutable {
        if (setup_) setup_();
        work(std::move(s));
    });
    return true;
}

bool Installer::write(const uint8_t* data, size_t size) {
    while (size > 0) {
        if (!current_.capacity()) {
            std::unique_lock lock(mutex_);
            changed_.wait(lock, [&] { return !empty_.empty() || failed_ || stopped_; });
            if (failed_ || stopped_) return false;
            current_ = std::move(empty_.front());
            empty_.pop_front();
            current_.clear();
        }
        const size_t n = std::min(size, kBlock - current_.size());
        current_.insert(current_.end(), data, data + n);
        data += n, size -= n;
        if (current_.size() < kBlock) continue;
        const std::lock_guard lock(mutex_);
        full_.push_back(std::exchange(current_, {}));
        changed_.notify_all();
    }
    return !stopped_;
}

bool Installer::end(bool complete, std::string& result) {
    {
        const std::lock_guard lock(mutex_);
        if (!current_.empty()) full_.push_back(std::exchange(current_, {}));
        ended_ = true, complete_ = complete;
        changed_.notify_all();
    }
    if (worker_.joinable()) worker_.join();
    bool good = false;
    {
        const std::lock_guard lock(mutex_);
        full_.clear(), empty_.clear();
        current_ = {};
        const InstallItem& item = items_.back();
        result = item.text;
        good = item.state == InstallItem::State::Done;
        LOG("install: %s", good ? "done" : result.c_str());
    }
    busy_ = false;
    ++changes_;
    return good;
}

void Installer::work(std::unique_ptr<nsp::Sink> sink) {
    nsp::Package package(*sink);
    bool good = true, all = false;
    while (good) {
        Block b;
        {
            std::unique_lock lock(mutex_);
            changed_.wait(lock, [&] { return !full_.empty() || ended_ || stopped_; });
            if (stopped_) break;
            if (full_.empty()) {
                all = complete_;
                break;
            }
            b = std::move(full_.front());
            full_.pop_front();
        }
        good = package.add(b.data(), b.size());
        change([&](InstallItem& i) {
            i.done += b.size();
            if (package.total()) i.total = std::max(i.total, package.total());
        });
        const std::lock_guard lock(mutex_);
        empty_.push_back(std::move(b));
        changed_.notify_all();
    }
    if (good && all) {
        change([](InstallItem& i) { i.state = InstallItem::State::Finishing; });
        good = package.finish();
    }
    sink.reset();  // removes what was not installed
    const bool done = good && all;
    if (done) ++installed_;
    change([&](InstallItem& i) {
        i.state = done ? InstallItem::State::Done : InstallItem::State::Failed;
        i.text = done ? package.note() : !good ? package.error() : stopped_ ? tr(kStopped) : tr("The connection was lost. Nothing of it was kept.");
    });
    const std::lock_guard lock(mutex_);
    failed_ = true;  // nothing takes blocks any more
    changed_.notify_all();
}

}  // namespace ltnx
