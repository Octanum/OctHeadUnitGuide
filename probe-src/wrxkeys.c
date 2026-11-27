/*
 * wrxkeys: watches the head unit's button device and prints one line per
 * event, for shell scripts to read:
 *
 *   press CODE        a button went down
 *   release CODE      a button came up
 *   hold CODE         a button has been held down for HOLD_SECONDS (printed
 *                     once per press)
 *   turn CODE VALUE   a rotary step (codes 402/403 send packed values, not
 *                     press/release)
 *
 * All panel and steering-wheel buttons arrive on /dev/input/event0 ("vkey01")
 * as ordinary Linux key events, whether or not the stock UI runs (trigger
 * test, 2026-11-15). Reading an input device does not take it away from
 * other readers, so the stock UI keeps getting the same events.
 *
 * Usage: wrxkeys [DEVICE] [HOLD_SECONDS]
 *   defaults: /dev/input/event0, 2
 */
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* Linux input_event on 32-bit ARM: 8-byte timeval, u16 type, u16 code, s32 value. */
struct input_event_32 { long sec, usec; unsigned short type, code; int value; };
#define EV_KEY 1

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

int main(int argc, char **argv)
{
    const char *device = argc > 1 ? argv[1] : "/dev/input/event0";
    double hold_seconds = argc > 2 ? atof(argv[2]) : 2.0;

    int fd = open(device, O_RDONLY);
    if (fd < 0) {
        perror(device);
        return 1;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);   /* one line at a time, for pipes */

    int held_code = -1;        /* the button currently down, if any */
    double held_since = 0;
    int hold_reported = 0;

    for (;;) {
        /* Wake at least every 100 ms so a hold is reported on time even if
         * the device sends no repeat events while the button stays down. */
        struct pollfd p = { fd, POLLIN, 0 };
        int ready = poll(&p, 1, 100);
        if (ready < 0) return 1;
        if (ready > 0) {
            struct input_event_32 ev;
            ssize_t got = read(fd, &ev, sizeof ev);
            if (got == 0) return 0;                 /* end of input (tests) */
            if (got != (ssize_t)sizeof ev) continue;
            if (ev.type != EV_KEY) continue;
            if (ev.code == 402 || ev.code == 403) {
                if (ev.value != 0) printf("turn %u %d\n", ev.code, ev.value);
                continue;
            }
            if (ev.value == 1) {
                printf("press %u\n", ev.code);
                held_code = ev.code;
                held_since = now();
                hold_reported = 0;
            } else if (ev.value == 0) {
                printf("release %u\n", ev.code);
                if (ev.code == held_code) held_code = -1;
            }
            /* value 2 = auto-repeat while held: nothing to print */
        }
        if (held_code >= 0 && !hold_reported && now() - held_since >= hold_seconds) {
            printf("hold %d\n", held_code);
            hold_reported = 1;
        }
    }
}
