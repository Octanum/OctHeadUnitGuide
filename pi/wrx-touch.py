#!/usr/bin/env python3
"""Turn WRX-TOUCH messages on the gadget's data port into touchscreen events,
and WRX-KEY NEXT/PREV (steering wheel track buttons in VIDEO) into LIVI's
next/previous song keys (N / B, LIVI's default bindings)."""

import errno
import fcntl
import os
from pathlib import Path
import select
import time
import tty

from evdev import AbsInfo, UInput, ecodes as e


WIDTH, HEIGHT = 800, 480
TOUCH_TIMEOUT = 0.7
DATA_PORT = Path("/sys/kernel/config/usb_gadget/wrx/functions/acm.data/port_num")
AUDIO_FLAG = Path("/run/wrx-audio-on")   # see wrx-audio-out.py
MEDIA_KEYS = {b"NEXT": e.KEY_N, b"PREV": e.KEY_B}   # LIVI bindings next / prev


class Touchscreen:
    def __init__(self, device, keyboard):
        self.device = device
        self.keyboard = keyboard
        self.position = None
        self.last_contact = 0
        self.contact_id = 0

    def update(self, x, y):
        self.last_contact = time.monotonic()
        if self.position is None:
            self.contact_id = (self.contact_id + 1) % 65536
            self.device.write(e.EV_KEY, e.BTN_TOUCH, 1)
            self.device.write(e.EV_ABS, e.ABS_MT_TRACKING_ID, self.contact_id)
        if self.position != (x, y):
            for code, value in (
                (e.ABS_X, x),
                (e.ABS_Y, y),
                (e.ABS_MT_POSITION_X, x),
                (e.ABS_MT_POSITION_Y, y),
            ):
                self.device.write(e.EV_ABS, code, value)
            self.device.syn()
            self.position = (x, y)

    def release(self):
        if self.position is not None:
            self.device.write(e.EV_KEY, e.BTN_TOUCH, 0)
            self.device.write(e.EV_ABS, e.ABS_MT_TRACKING_ID, -1)
            self.device.syn()
            self.position = None

    def message(self, line):
        fields = line.split()
        # The head unit's audio receiver asks for the audio stream; the
        # sender (wrx-audio-out) streams only while this flag exists.
        if fields == [b"WRX-AUDIO", b"ON"]:
            AUDIO_FLAG.touch()
        elif fields == [b"WRX-AUDIO", b"OFF"]:
            AUDIO_FLAG.unlink(missing_ok=True)
        elif len(fields) == 2 and fields[0] == b"WRX-KEY" and fields[1] in MEDIA_KEYS:
            key = MEDIA_KEYS[fields[1]]
            self.keyboard.write(e.EV_KEY, key, 1)
            self.keyboard.syn()
            self.keyboard.write(e.EV_KEY, key, 0)
            self.keyboard.syn()
        elif fields == [b"WRX-TOUCH", b"U"]:
            self.release()
        elif len(fields) == 4 and fields[:2] == [b"WRX-TOUCH", b"T"]:
            try:
                x, y = map(int, fields[2:])
            except ValueError:
                return
            if 0 <= x < WIDTH and 0 <= y < HEIGHT:
                self.update(x, y)


def read_port(fd, screen):
    pending = b""
    raw = False
    while True:
        if time.monotonic() - screen.last_contact > TOUCH_TIMEOUT:
            screen.release()
        try:
            # Fast uploads hold this same lock while waiting for their ACKs.
            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            pending = b""
            time.sleep(0.05)
            continue
        readable = []
        try:
            if not raw:
                tty.setraw(fd)
                raw = True
            readable, _, _ = select.select([fd], [], [], 0)
            if readable:
                chunk = os.read(fd, 1024)
                if not chunk:
                    return
                *lines, pending = (pending + chunk).split(b"\n")
                for line in lines:
                    screen.message(line)
                if len(pending) > 64:
                    pending = b""
        except BlockingIOError:
            pass
        finally:
            fcntl.flock(fd, fcntl.LOCK_UN)
        if not readable:
            time.sleep(0.02)


def main():
    x_axis = AbsInfo(0, 0, WIDTH - 1, 0, 0, 4)
    y_axis = AbsInfo(0, 0, HEIGHT - 1, 0, 0, 4)
    capabilities = {
        e.EV_KEY: [e.BTN_TOUCH],
        e.EV_ABS: [
            (e.ABS_X, x_axis),
            (e.ABS_Y, y_axis),
            (e.ABS_MT_SLOT, AbsInfo(0, 0, 0, 0, 0, 0)),
            (e.ABS_MT_TRACKING_ID, AbsInfo(0, 0, 65535, 0, 0, 0)),
            (e.ABS_MT_POSITION_X, x_axis),
            (e.ABS_MT_POSITION_Y, y_axis),
        ],
    }
    with UInput(capabilities, name="WRX Touchscreen", input_props=[e.INPUT_PROP_DIRECT]) as device, \
            UInput({e.EV_KEY: list(MEDIA_KEYS.values())}, name="WRX Wheel Keys") as keyboard:
        screen = Touchscreen(device, keyboard)
        while True:
            try:
                port = DATA_PORT.read_text().strip()
                fd = os.open(f"/dev/ttyGS{port}", os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
                try:
                    read_port(fd, screen)
                finally:
                    os.close(fd)
            except OSError as error:
                if error.errno not in (errno.ENOENT, errno.ENODEV, errno.EIO, errno.ENXIO):
                    raise
            finally:
                screen.release()
            time.sleep(0.3)


if __name__ == "__main__":
    main()
