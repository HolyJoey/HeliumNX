// Copyright (C) 2026 HolyJoey
// SPDX-License-Identifier: GPL-3.0-only
// The Switch's USB port as an MTP device (usb:ds, firmware 5.0.0 and later).
// The port has one owner at a time: this fails while another program has it.
#include "platform/nx/usb_nx.hpp"

#include <switch.h>

#include <malloc.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/log.hpp"

namespace ltnx {
namespace {

using mtp::Io;

constexpr u64 kMs = 1'000'000;
constexpr u8 kCancelRequest = 0x64, kStatusRequest = 0x67;  // PTP class requests

class NxPipe final : public mtp::Pipe {
public:
    NxPipe() {
        ueventCreate(&stopEvent_, false);
        ctrl_ = static_cast<u8*>(memalign(0x1000, 0x1000));
    }
    ~NxPipe() override {
        if (open_) {
            usbDsDisable();
            usbDsExit();  // closes the interface and its endpoints too
        }
        std::free(ctrl_);
    }

    Result open() {
        if (!ctrl_) return MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
        if (const Result rc = usbDsInitialize(); R_FAILED(rc)) return rc;
        open_ = true;
        const char* step = "";
        const Result rc = setup(step);
        if (R_FAILED(rc)) LOG("usb: %s: 0x%x", step, rc);
        return rc;
    }

    bool ready(int timeoutMs) override {
        const u64 until = armGetSystemTick() + armNsToTicks(u64(timeoutMs) * kMs);
        while (!stopped_) {
            if (configured()) {
                UsbDeviceSpeed speed = UsbDeviceSpeed_High;
                if (hosversionAtLeast(8, 0, 0)) usbDsGetSpeed(&speed);
                packet_ = speed == UsbDeviceSpeed_Super ? 1024 : speed == UsbDeviceSpeed_Full ? 64 : 512;
                LOG("usb: USB %s", speed == UsbDeviceSpeed_Super ? "3" : speed == UsbDeviceSpeed_Full ? "1" : "2");
                return true;
            }
            const u64 now = armGetSystemTick();
            if (now >= until) return false;
            s32 which = -1;
            waitMulti(&which, armTicksToNs(until - now), waiterForUEvent(&stopEvent_), waiterForEvent(usbDsGetStateChangeEvent()));
            if (which == 1) eventClear(usbDsGetStateChangeEvent());
        }
        return false;
    }

    Io read(uint8_t* buf, size_t size, size_t& got, int timeoutMs) override { return transfer(out_, buf, size, got, timeoutMs); }
    Io write(const uint8_t* buf, size_t size, int timeoutMs) override {
        size_t sent = 0;
        const Io io = transfer(in_, size ? const_cast<uint8_t*>(buf) : ctrl_ + 0x800, size, sent, timeoutMs);
        return io == Io::Ok && sent != size ? Io::Cancelled : io;
    }
    size_t packetSize() const override { return packet_; }
    void stop() override {
        stopped_ = true;
        ueventSignal(&stopEvent_);
    }

private:
    static bool configured() {
        UsbState state = UsbState_Detached;
        return R_SUCCEEDED(usbDsGetState(&state)) && state == UsbState_Configured;
    }

    Result setup(const char*& step) {
#define TRY(what, call)                                    \
    do {                                                   \
        step = what;                                       \
        if (const Result rc = call; R_FAILED(rc)) return rc; \
    } while (0)
        static const u16 kLanguage = 0x0409;
        u8 maker = 0, product = 0, serial = 0, name = 0;
        TRY("clear", usbDsClearDeviceData());
        TRY("language", usbDsAddUsbLanguageStringDescriptor(nullptr, &kLanguage, 1));
        TRY("maker", usbDsAddUsbStringDescriptor(&maker, "Nintendo"));
        TRY("product", usbDsAddUsbStringDescriptor(&product, "Nintendo Switch"));
        TRY("serial", usbDsAddUsbStringDescriptor(&serial, "HolyLauncher"));  // not the console's own
        TRY("name", usbDsAddUsbStringDescriptor(&name, "MTP"));  // Windows and libmtp look for it

        usb_device_descriptor dev {};
        dev.bLength = USB_DT_DEVICE_SIZE;
        dev.bDescriptorType = USB_DT_DEVICE;
        dev.idVendor = 0x057e;
        dev.idProduct = 0x201d;
        dev.bcdDevice = 0x0100;
        dev.iManufacturer = maker;
        dev.iProduct = product;
        dev.iSerialNumber = serial;
        dev.bNumConfigurations = 1;
        dev.bMaxPacketSize0 = 0x40;
        dev.bcdUSB = 0x0110;
        TRY("USB 1", usbDsSetUsbDeviceDescriptor(UsbDeviceSpeed_Full, &dev));
        dev.bcdUSB = 0x0200;
        TRY("USB 2", usbDsSetUsbDeviceDescriptor(UsbDeviceSpeed_High, &dev));
        dev.bcdUSB = 0x0300;
        dev.bMaxPacketSize0 = 0x09;  // 2^9
        TRY("USB 3", usbDsSetUsbDeviceDescriptor(UsbDeviceSpeed_Super, &dev));
        static const u8 kBos[] = {
            5, USB_DT_BOS, 22, 0, 2,
            7, USB_DT_DEVICE_CAPABILITY, 2, 0x02, 0, 0, 0,                 // USB 2 extension: LPM
            10, USB_DT_DEVICE_CAPABILITY, 3, 0, 0x0e, 0, 3, 0, 0, 0,       // SuperSpeed: full, high and super
        };
        TRY("BOS", usbDsSetBinaryObjectStore(kBos, sizeof kBos));

        TRY("interface", usbDsRegisterInterface(&interface_));
        const u8 number = interface_->interface_index;
        usb_interface_descriptor intf {};
        intf.bLength = USB_DT_INTERFACE_SIZE;
        intf.bDescriptorType = USB_DT_INTERFACE;
        intf.bInterfaceNumber = number;
        intf.bNumEndpoints = 3;
        intf.bInterfaceClass = USB_CLASS_IMAGE;
        intf.bInterfaceSubClass = 1;
        intf.bInterfaceProtocol = 1;
        intf.iInterface = name;
        usb_endpoint_descriptor in {}, out {}, event {};
        in.bLength = out.bLength = event.bLength = USB_DT_ENDPOINT_SIZE;
        in.bDescriptorType = out.bDescriptorType = event.bDescriptorType = USB_DT_ENDPOINT;
        in.bEndpointAddress = u8(USB_ENDPOINT_IN | (number + 1));
        out.bEndpointAddress = u8(USB_ENDPOINT_OUT | (number + 1));
        event.bEndpointAddress = u8(USB_ENDPOINT_IN | (number + 2));
        in.bmAttributes = out.bmAttributes = USB_TRANSFER_TYPE_BULK;
        event.bmAttributes = USB_TRANSFER_TYPE_INTERRUPT;
        event.wMaxPacketSize = 0x18;
        event.bInterval = 6;
        usb_ss_endpoint_companion_descriptor bulk {}, small {};
        bulk.bLength = small.bLength = USB_DT_SS_ENDPOINT_COMPANION_SIZE;
        bulk.bDescriptorType = small.bDescriptorType = USB_DT_SS_ENDPOINT_COMPANION;
        bulk.bMaxBurst = 0x0f;
        small.wBytesPerInterval = 0x18;

        for (const UsbDeviceSpeed speed : {UsbDeviceSpeed_Full, UsbDeviceSpeed_High, UsbDeviceSpeed_Super}) {
            const bool super = speed == UsbDeviceSpeed_Super;
            in.wMaxPacketSize = out.wMaxPacketSize = super ? 1024 : speed == UsbDeviceSpeed_High ? 512 : 64;
            TRY("descriptors", usbDsInterface_AppendConfigurationData(interface_, speed, &intf, USB_DT_INTERFACE_SIZE));
            for (const auto* ep : {&in, &out, &event}) {
                TRY("endpoint descriptors", usbDsInterface_AppendConfigurationData(interface_, speed, ep, USB_DT_ENDPOINT_SIZE));
                if (super)
                    TRY("companions", usbDsInterface_AppendConfigurationData(interface_, speed, ep == &event ? &small : &bulk,
                                                                             USB_DT_SS_ENDPOINT_COMPANION_SIZE));
            }
        }
        TRY("endpoint in", usbDsInterface_RegisterEndpoint(interface_, &in_, in.bEndpointAddress));
        TRY("endpoint out", usbDsInterface_RegisterEndpoint(interface_, &out_, out.bEndpointAddress));
        TRY("endpoint event", usbDsInterface_RegisterEndpoint(interface_, &event_, event.bEndpointAddress));
        TRY("enable interface", usbDsInterface_EnableInterface(interface_));
        TRY("enable", usbDsEnable());
#undef TRY
        usbDsEndpoint_SetZlt(in_, false);  // the empty packets are sent where the protocol wants them
        return 0;
    }

    // One buffer over one endpoint. While it waits it also looks after the cable, stop() and
    // what the PC asks beside the data (cancel, status).
    Io transfer(UsbDsEndpoint* ep, void* buf, size_t size, size_t& got, int timeoutMs) {
        got = 0;
        if (stopped_) return Io::Stopped;
        if (!configured()) return Io::Gone;
        u32 urb = 0;
        if (const Result rc = usbDsEndpoint_PostBufferAsync(ep, buf, size, &urb); R_FAILED(rc)) {
            LOG("usb: transfer of %zu: 0x%x", size, rc);
            return configured() ? Io::Cancelled : Io::Gone;
        }
        const u64 until = armGetSystemTick() + armNsToTicks(u64(timeoutMs < 0 ? 0 : timeoutMs) * kMs);
        Io why = Io::Ok;
        while (why == Io::Ok) {
            u64 wait = UINT64_MAX;
            if (timeoutMs >= 0) {
                const u64 now = armGetSystemTick();
                wait = now < until ? armTicksToNs(until - now) : 0;
            }
            s32 which = -1;
            const Result rc = waitMulti(&which, wait, waiterForEvent(&ep->CompletionEvent), waiterForUEvent(&stopEvent_),
                                        waiterForEvent(usbDsGetStateChangeEvent()), waiterForEvent(&interface_->SetupEvent));
            if (R_FAILED(rc)) why = Io::Timeout;
            else if (which == 0) break;
            else if (which == 1) why = Io::Stopped;
            else if (which == 2) {
                eventClear(usbDsGetStateChangeEvent());
                if (!configured()) why = Io::Gone;
            } else if (which == 3) {
                eventClear(&interface_->SetupEvent);
                if (answerSetup()) why = Io::Cancelled;
            }
        }
        if (why != Io::Ok) {  // take the buffer back before anyone uses it again
            usbDsEndpoint_Cancel(ep);
            eventWait(&ep->CompletionEvent, 500 * kMs);
        }
        eventClear(&ep->CompletionEvent);
        UsbDsReportData report {};
        u32 done = 0;
        Result rc = usbDsEndpoint_GetReportData(ep, &report);
        if (R_SUCCEEDED(rc)) rc = usbDsParseReportData(&report, urb, nullptr, &done);
        got = done;
        if (why == Io::Timeout && R_SUCCEEDED(rc) && done > 0) return Io::Ok;  // it came just in time
        if (why != Io::Ok) return why;
        if (R_SUCCEEDED(rc)) return Io::Ok;
        return configured() ? Io::Cancelled : Io::Gone;
    }

    // True: the PC gave up on the transfer that is going on.
    bool answerSetup() {
        struct Setup {
            u8 type, request;
            u16 value, index, length;
        } s {};
        static_assert(sizeof(Setup) == 8);
        if (R_FAILED(usbDsInterface_GetSetupPacket(interface_, ctrl_, sizeof s))) return false;
        std::memcpy(&s, ctrl_, sizeof s);
        const bool classRequest = (s.type & (3 << 5)) == USB_REQUEST_TYPE_CLASS, toPc = s.type & USB_ENDPOINT_IN;
        if (classRequest && toPc && s.request == kStatusRequest) {
            static const u8 kOk[] = {4, 0, 0x01, 0x20};
            std::memcpy(ctrl_, kOk, sizeof kOk);
            if (control(true, std::min<size_t>(s.length, sizeof kOk))) control(false, 0);
            return false;
        }
        if (classRequest && !toPc && s.request == kCancelRequest) {
            if (s.length == 0 || control(false, std::min<size_t>(s.length, 64))) control(true, 0);
            LOG("usb: the PC stopped a copy");
            return true;
        }
        usbDsInterface_StallCtrl(interface_);
        return false;
    }

    bool control(bool toPc, size_t size) {
        u32 urb = 0;
        Event* e = toPc ? &interface_->CtrlInCompletionEvent : &interface_->CtrlOutCompletionEvent;
        const Result rc = toPc ? usbDsInterface_CtrlInPostBufferAsync(interface_, ctrl_, size, &urb)
                               : usbDsInterface_CtrlOutPostBufferAsync(interface_, ctrl_, size, &urb);
        if (R_FAILED(rc) || R_FAILED(eventWait(e, 500 * kMs))) return false;
        eventClear(e);
        UsbDsReportData report {};  // read, or the next one is refused
        if (toPc) usbDsInterface_GetCtrlInReportData(interface_, &report);
        else usbDsInterface_GetCtrlOutReportData(interface_, &report);
        return true;
    }

    bool open_ = false;
    std::atomic<bool> stopped_ {false};
    UEvent stopEvent_ {};
    u8* ctrl_ = nullptr;  // one page: control transfers in the first half, empty packets in the second
    size_t packet_ = 512;
    UsbDsInterface* interface_ = nullptr;
    UsbDsEndpoint *in_ = nullptr, *out_ = nullptr, *event_ = nullptr;
};

}  // namespace

std::unique_ptr<mtp::Pipe> openUsbPort(std::string& error) {
    if (hosversionBefore(5, 0, 0)) {
        error = "Needs system version 5.0.0 or later";
        return nullptr;
    }
    auto pipe = std::make_unique<NxPipe>();
    if (const Result rc = pipe->open(); R_FAILED(rc)) {
        char text[96];
        std::snprintf(text, sizeof text, "Another app is using USB (%X)", rc);
        error = text;
        return nullptr;
    }
    return pipe;
}

}  // namespace ltnx
