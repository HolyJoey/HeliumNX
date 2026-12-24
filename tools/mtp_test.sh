#!/bin/bash
# Copyright (C) 2026 HolyJoey
# SPDX-License-Identifier: GPL-3.0-only
# Dev tool: starts or stops mtp-gadget on a virtual USB port of this PC (needs root).
#   sudo tools/mtp_test.sh start <mtp-gadget> <folder> <log>     sudo tools/mtp_test.sh stop
G=/sys/kernel/config/usb_gadget/holylauncher; F=/run/holylauncher-ffs
stop() {
    [ -d $G ] && echo "" > $G/UDC 2>/dev/null
    [ -f /run/holylauncher-gadget.pid ] && kill "$(cat /run/holylauncher-gadget.pid)" 2>/dev/null; rm -f /run/holylauncher-gadget.pid
    sleep 0.3
    mountpoint -q $F && umount $F; rmdir $F 2>/dev/null
    if [ -d $G ]; then rm -f $G/configs/c.1/ffs.mtp; rmdir $G/configs/c.1/strings/0x409 $G/configs/c.1 $G/functions/ffs.mtp $G/strings/0x409 $G; fi
    rmmod dummy_hcd usb_f_fs libcomposite udc_core 2>/dev/null; true
}
if [ "$1" = stop ]; then stop; exit; fi
set -e
modprobe libcomposite; modprobe usb_f_fs; modprobe dummy_hcd
mkdir -p $G; cd $G
echo 0x057e > idVendor; echo 0x201d > idProduct; echo 0x0100 > bcdDevice; echo 0x0200 > bcdUSB
mkdir -p strings/0x409 configs/c.1/strings/0x409 functions/ffs.mtp
echo Nintendo > strings/0x409/manufacturer; echo "Nintendo Switch" > strings/0x409/product; echo HolyLauncher > strings/0x409/serialnumber
echo MTP > configs/c.1/strings/0x409/configuration
ln -s functions/ffs.mtp configs/c.1/
mkdir -p $F; mount -t functionfs mtp $F
"$2" $F "$3" > "$4" 2>&1 & echo $! > /run/holylauncher-gadget.pid
for _ in $(seq 30); do grep -q ready "$4" && break; sleep 0.1; done
echo "$(ls /sys/class/udc | grep dummy | head -1)" > UDC
