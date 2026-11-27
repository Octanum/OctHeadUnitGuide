/*
 * wrxkey: switches the colour key ("transparency") on the head unit's main
 * graphics layer on or off, by calling the stock ModeManager client library
 * exactly the way the stock UI (qtapp) does it. Used ONLY by the CAMERA tile.
 *
 *   wrxkey on    key colour 0x000800 on layer 1 (/dev/fb0, graphics0, "HMI")
 *   wrxkey off   transparency off again
 *
 * Why: the backup camera is on a video layer under the graphics layer. The
 * graphics layer ignores per-pixel alpha; instead, while the colour key is on,
 * every pixel of exactly the key colour shows the video layer through it.
 * qtapp switches the key on and fills the camera area with that colour; its
 * guide lines and warning are drawn on top in other colours.
 *
 * Found in the stock code (2026-11-15):
 *   - libModeManager.so: MMGR_DCTR_SetLayerTransparent(handle, layer, colour,
 *     enable). The handle is only checked for being non-NULL. The other three
 *     arrive as one struct passed by value. Layer 0 = /dev/fb2, 1 = /dev/fb0,
 *     2 = /dev/fb1, 3 = video (refused). It opens that /dev/fbN and sets the
 *     region parameters with TI's framebuffer ioctls (0x80304e03 get,
 *     0x40304e02 set).
 *   - qtapp calls it with layer 1, colour 0x800, enable 1 (and later toggles
 *     enable with the same colour).
 * Opening /dev/fb0 is a "dummy open" here: the GPU driver (omaplfb) already
 * holds fb0 open, so the screen driver only counts users and does not create
 * or start anything in the video coprocessor (see ti81xxfb_open analysis).
 */
#include <stdio.h>
#include <string.h>

struct layer_transparent {
    int layer;               /* 1 = /dev/fb0, the main ("HMI") graphics layer */
    unsigned long colour;    /* key colour, 0xRRGGBB */
    int enable;              /* 1 = on, 0 = off */
};
int MMGR_DCTR_SetLayerTransparent(void *handle, struct layer_transparent t);

#define HMI_LAYER 1
#define KEY_COLOUR 0x000800UL

int main(int argc, char **argv)
{
    if (argc != 2 || (strcmp(argv[1], "on") && strcmp(argv[1], "off"))) {
        fprintf(stderr, "usage: wrxkey on|off\n");
        return 2;
    }
    static int handle = 1;   /* any non-NULL pointer; the library only checks it */
    struct layer_transparent t = { HMI_LAYER, KEY_COLOUR, strcmp(argv[1], "on") == 0 };
    int rc = MMGR_DCTR_SetLayerTransparent(&handle, t);
    printf("wrxkey: layer %d colour 0x%06lx %s -> result %d\n", t.layer, t.colour,
           t.enable ? "on" : "off", rc);
    return rc == 0 ? 0 : 1;
}
