// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// Dev tool: core/mtp.cpp as a USB device on a Linux PC, through FunctionFS.
// With the dummy_hcd module the same PC is the host too, so the protocol is tested
// against a real MTP client without a console. tools/mtp_test.sh sets it up.
//   mtp-gadget <functionfs mount> <folder to share>
#include <endian.h>
#include <fcntl.h>
#include <linux/usb/functionfs.h>
#include <poll.h>
#include <pthread.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

#include "core/mtp.hpp"

using namespace ltnx::mtp;

namespace {

struct __attribute__((packed)) Descriptors {
    usb_functionfs_descs_head_v2 head;
    __le32 fsCount, hsCount;
    struct __attribute__((packed)) Set {
        usb_interface_descriptor intf;
        usb_endpoint_descriptor_no_audio in, out, event;
    } fs, hs;
};
struct __attribute__((packed)) Strings {
    usb_functionfs_strings_head head;
    __le16 lang;
    char name[4];
};

Descriptors::Set setFor(uint16_t packet) {
    Descriptors::Set s {};
    s.intf = {sizeof s.intf, USB_DT_INTERFACE, 0, 0, 3, 6, 1, 1, 1};
    s.in = {sizeof s.in, USB_DT_ENDPOINT, 1 | USB_DIR_IN, USB_ENDPOINT_XFER_BULK, htole16(packet), 0};
    s.out = {sizeof s.out, USB_DT_ENDPOINT, 2 | USB_DIR_OUT, USB_ENDPOINT_XFER_BULK, htole16(packet), 0};
    s.event = {sizeof s.event, USB_DT_ENDPOINT, 3 | USB_DIR_IN, USB_ENDPOINT_XFER_INT, htole16(24), 6};
    return s;
}

class FfsPipe final : public Pipe {
public:
    bool open(const std::string& dir) {
        ep0_ = ::open((dir + "/ep0").c_str(), O_RDWR);
        if (ep0_ < 0) return false;
        Descriptors d {};
        d.head = {htole32(FUNCTIONFS_DESCRIPTORS_MAGIC_V2), htole32(sizeof d), htole32(FUNCTIONFS_HAS_FS_DESC | FUNCTIONFS_HAS_HS_DESC)};
        d.fsCount = d.hsCount = htole32(4);
        d.fs = setFor(64), d.hs = setFor(512);
        Strings s {{htole32(FUNCTIONFS_STRINGS_MAGIC), htole32(sizeof s), htole32(1), htole32(1)}, htole16(0x409), "MTP"};
        if (write_(ep0_, &d, sizeof d) != ssize_t(sizeof d) || write_(ep0_, &s, sizeof s) != ssize_t(sizeof s)) return false;
        in_ = ::open((dir + "/ep1").c_str(), O_RDWR);
        out_ = ::open((dir + "/ep2").c_str(), O_RDWR);
        user_ = pthread_self();
        std::thread([this] { events(); }).detach();
        return in_ >= 0 && out_ >= 0;
    }
    bool ready(int timeoutMs) override {
        user_ = pthread_self();
        for (int i = 0; i < timeoutMs / 10 && !enabled_; ++i) usleep(10000);
        return enabled_;
    }
    Io read(uint8_t* buf, size_t size, size_t& got, int) override {
        got = 0;
        if (const Io io = before(); io != Io::Ok) return io;
        const ssize_t n = ::read(out_, buf, size);
        if (n < 0) return failed();
        got = size_t(n);
        return Io::Ok;
    }
    Io write(const uint8_t* buf, size_t size, int) override {
        if (const Io io = before(); io != Io::Ok) return io;
        return ::write(in_, buf, size) == ssize_t(size) ? Io::Ok : failed();
    }
    size_t packetSize() const override { return 512; }
    void stop() override { stopped_ = true; }

private:
    static ssize_t write_(int fd, const void* d, size_t n) { return ::write(fd, d, n); }
    Io before() {
        cancelled_ = false;
        return stopped_ ? Io::Stopped : enabled_ ? Io::Ok : Io::Gone;
    }
    Io failed() {
        std::printf("transfer: %s, enabled %d\n", std::strerror(errno), int(enabled_));
        std::fflush(stdout);
        return stopped_ ? Io::Stopped : !enabled_ ? Io::Gone : cancelled_ ? Io::Cancelled : errno == EINTR ? Io::Timeout : Io::Gone;
    }
    void events() {
        for (usb_functionfs_event e; ::read(ep0_, &e, sizeof e) == ssize_t(sizeof e);) {
            std::printf("event %d request 0x%x\n", e.type, e.type == FUNCTIONFS_SETUP ? e.u.setup.bRequest : 0);
            if (e.type == FUNCTIONFS_ENABLE) enabled_ = true;
            if (e.type == FUNCTIONFS_DISABLE || e.type == FUNCTIONFS_UNBIND) enabled_ = false, pthread_kill(user_, SIGUSR1);
            if (e.type != FUNCTIONFS_SETUP) continue;
            uint8_t b[64] = {4, 0, 0x01, 0x20};
            const auto& s = e.u.setup;
            if (s.bRequest == 0x67 && (s.bRequestType & USB_DIR_IN)) {
                (void)!::write(ep0_, b, 4);
            } else if (s.bRequest == 0x64) {
                (void)!::read(ep0_, b, std::min<size_t>(sizeof b, le16toh(s.wLength)));
                std::puts("cancel");
                cancelled_ = true;
                pthread_kill(user_, SIGUSR1);
            } else if (s.bRequestType & USB_DIR_IN) {
                (void)!::read(ep0_, nullptr, 0);  // stall
            } else {
                (void)!::write(ep0_, nullptr, 0);
            }
            std::fflush(stdout);
        }
    }
    int ep0_ = -1, in_ = -1, out_ = -1;
    std::atomic<pthread_t> user_ {};
    std::atomic<bool> enabled_ {false}, stopped_ {false}, cancelled_ {false};
};

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return std::fprintf(stderr, "mtp-gadget <functionfs mount> <folder>\n"), 1;
    struct sigaction sa {};
    sa.sa_handler = [](int) {};  // only to interrupt a transfer
    sigaction(SIGUSR1, &sa, nullptr);
    FfsPipe pipe;
    if (!pipe.open(argv[1])) return std::perror("functionfs"), 1;
    std::puts("ready");
    std::fflush(stdout);
    Server server(argv[2], pipe, {});
    for (;;) {
        if (!pipe.ready(1000)) continue;
        server.serve();
        std::printf("gone, %u changes\n", server.changes());
        std::fflush(stdout);
    }
}
