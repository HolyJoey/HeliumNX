// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
#include "core/time_sync.hpp"
#include "core/i18n.hpp"

#include <cerrno>
#include <cstring>
#include <netdb.h>
#include <random>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <utility>

#include "core/http.hpp"
#include "core/log.hpp"

namespace ltnx {
namespace {

constexpr size_t kOriginate = 24, kTransmit = 40;  // where those times are in a packet
constexpr uint64_t kFrom1900 = 2'208'988'800;      // NTP counts from 1900, Unix from 1970

uint64_t bigEndian(const uint8_t* p, int bytes) {
    uint64_t v = 0;
    for (int i = 0; i < bytes; ++i) v = v << 8 | p[i];
    return v;
}

uint64_t ask(const char* server) {
    addrinfo want {};
    want.ai_family = AF_INET;
    want.ai_socktype = SOCK_DGRAM;
    addrinfo* found = nullptr;
    if (const int e = getaddrinfo(server, "123", &want, &found); e != 0 || !found) {
        LOG("time: %s not found: %d", server, e);
        return 0;
    }
    uint64_t when = 0;
    const int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s >= 0) {
        const timeval wait {2, 0};
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
        std::random_device random;
        const uint64_t mark = uint64_t(random()) << 32 | random();
        const NtpPacket question = ntpQuestion(mark);
        NtpPacket answer {};
        // Connected: only this server's answer comes in.
        if (connect(s, found->ai_addr, found->ai_addrlen) == 0 && send(s, question.data(), question.size(), 0) == ssize_t(question.size())) {
            const ssize_t n = recv(s, answer.data(), answer.size(), 0);
            when = n > 0 ? ntpTime(answer, size_t(n), mark) : 0;
        }
        if (!when) LOG("time: no good answer from %s: %s", server, std::strerror(errno));
        close(s);
    }
    freeaddrinfo(found);
    return when;
}

}  // namespace

NtpPacket ntpQuestion(uint64_t mark) {
    NtpPacket p {};
    p[0] = 4 << 3 | 3;  // version 4, from a client
    for (size_t i = 0; i < 8; ++i) p[kTransmit + i] = uint8_t(mark >> (56 - 8 * i));
    return p;
}

uint64_t ntpTime(const NtpPacket& answer, size_t size, uint64_t mark) {
    const bool server = (answer[0] & 7) == 4, inStep = answer[0] >> 6 != 3;
    const bool usable = answer[1] >= 1 && answer[1] <= 15;  // 0: it asks to be left alone
    if (size < answer.size() || !server || !inStep || !usable || bigEndian(&answer[kOriginate], 8) != mark) return 0;
    uint64_t seconds = bigEndian(&answer[kTransmit], 4);
    if (seconds == 0) return 0;
    if (seconds < 1ULL << 31) seconds += 1ULL << 32;  // the count starts again in 2036
    return seconds - kFrom1900;
}

void TimeSync::start(std::function<void()> threadSetup, std::function<bool(uint64_t)> set) {
    if (busy()) return;
    done_ = stop_ = false;
    worker_ = std::thread([this, setup = std::move(threadSetup), set = std::move(set)] {
        if (setup) setup();
        work(set);
        done_ = true;
    });
}

void TimeSync::stop() {
    stop_ = true;
    if (worker_.joinable()) worker_.join();
}

std::string TimeSync::text() {
    if (busy()) {
        if (!done_) return tr("Asking for the time\xE2\x80\xA6");
        worker_.join();
    }
    return result_;
}

void TimeSync::work(const std::function<bool(uint64_t)>& set) {
    const http::Session network;  // keeps the sockets open
    uint64_t when = 0;
    for (const char* server : {"time.cloudflare.com", "time.google.com"}) {
        if (when || stop_) break;
        when = ask(server);
    }
    if (stop_) return;
    known_ = when != 0;
    if (!when) result_ = tr("No answer from the time servers");
    else result_ = set(when) ? tr("Done, the clock is right") : tr("The console refused it");
    LOG("time: %s (%llu)", result_.c_str(), static_cast<unsigned long long>(when));
}

}  // namespace ltnx
