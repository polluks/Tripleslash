/*
 * amiga_main.c - Tripleslash (Apple III emulator): platform layer for AmigaOS 3 (vbcc +aos68k), AmigaOS 4 and
 * MorphOS, graphics.library only (no CGX, no SDL, no C++).
 * Build switches: A3_MANUAL_LIBS (open libraries by hand, build without
 * -lauto) and A3_NO_DOUBLE (560x192 output without line doubling).
 * Otherwise libraries are expected to be opened by auto-open (libauto, clib2/libnix).
 */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/intuitionbase.h>
#include <graphics/gfxbase.h>
#include <stdlib.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <stdio.h>
#include <string.h>
#include "a3.h"

#ifdef __GNUC__
__attribute__((used))
#endif
static const char version_tag[] = "$VER: Tripleslash 0.1 (16.12.2026)";

#define FBW  A3_FBW
#define FBH  A3_FBH
#define OUTW A3_FBW
#ifdef A3_NO_DOUBLE
#define OUTH FBH                    /* no line doubling (68k) */
#else
#define OUTH 384                    /* lines doubled */
#endif

/* approx. 1.79 MHz / 50 Hz; use 29833 for a 60 Hz display */
#define CYCLES_PER_FRAME 35800UL

static UBYTE fb[FBW * FBH];
#ifndef A3_NO_DOUBLE
static UBYTE out[OUTW * OUTH];
#endif

#ifdef A3_MANUAL_LIBS               /* vbcc +aos68k: build without -lauto */
struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static void close_libs(void)
{
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
}
#endif

/* placeholder palette (Apple II lo-res style) - check against the real Apple III color table */
static const UBYTE rgb[16][3] = {
    {0x00,0x00,0x00},{0xDD,0x00,0x33},{0x00,0x00,0x99},{0xDD,0x22,0xDD},
    {0x00,0x77,0x22},{0x55,0x55,0x55},{0x22,0x22,0xFF},{0x66,0xAA,0xFF},
    {0x88,0x55,0x00},{0xFF,0x66,0x00},{0xAA,0xAA,0xAA},{0xFF,0x99,0x88},
    {0x11,0xDD,0x00},{0xFF,0xFF,0x00},{0x44,0xFF,0x99},{0xFF,0xFF,0xFF}
};

static void set_palette(struct Screen *s)
{
    ULONG t[2 + 16 * 3];
    int i;
    t[0] = (16UL << 16) | 0;
    for (i = 0; i < 16; i++) {
        t[1 + i * 3 + 0] = (ULONG)rgb[i][0] * 0x01010101UL;
        t[1 + i * 3 + 1] = (ULONG)rgb[i][1] * 0x01010101UL;
        t[1 + i * 3 + 2] = (ULONG)rgb[i][2] * 0x01010101UL;
    }
    t[1 + 16 * 3] = 0;
    LoadRGB32(&s->ViewPort, t);
}

/* Amiga rawkey -> Apple III key code (arrows as on the Apple II family; verify) */
static int map_raw(UWORD code, UBYTE *key)
{
    switch (code) {
    case 0x4C: *key = 0x0B; return 1;   /* up    */
    case 0x4D: *key = 0x0A; return 1;   /* down  */
    case 0x4E: *key = 0x15; return 1;   /* right */
    case 0x4F: *key = 0x08; return 1;   /* left  */
    }
    return 0;
}

int main(int argc, char **argv)
{
    struct Screen *scr;
    struct Window *win;
    BOOL run = TRUE;

#ifdef A3_MANUAL_LIBS
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((CONST_STRPTR)"intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary((CONST_STRPTR)"graphics.library", 40);
    atexit(close_libs);
    if (!IntuitionBase || !GfxBase) {
        puts("requires intuition.library 39 and graphics.library 40");
        return 20;
    }
#endif

    if (!a3_init(argc > 1 ? argv[1] : NULL)) {
        puts("a3_init failed");
        return 20;
    }

    scr = OpenScreenTags(NULL,
        SA_Width, OUTW, SA_Height, OUTH, SA_Depth, 4,
        SA_Type, CUSTOMSCREEN, SA_Quiet, TRUE, SA_ShowTitle, FALSE,
        SA_Title, (ULONG)"Tripleslash", TAG_DONE);
    if (!scr) { a3_shutdown(); return 20; }
    set_palette(scr);

    win = OpenWindowTags(NULL,
        WA_CustomScreen, (ULONG)scr, WA_Left, 0, WA_Top, 0,
        WA_Width, OUTW, WA_Height, OUTH,
        WA_Borderless, TRUE, WA_Backdrop, TRUE, WA_Activate, TRUE,
        WA_RMBTrap, TRUE,
        WA_IDCMP, IDCMP_VANILLAKEY | IDCMP_RAWKEY, TAG_DONE);
    if (!win) { CloseScreen(scr); a3_shutdown(); return 20; }

    while (run) {
        struct IntuiMessage *msg;
#ifndef A3_NO_DOUBLE
        int y;
#endif

        while ((msg = (struct IntuiMessage *)GetMsg(win->UserPort))) {
            ULONG cls = msg->Class;
            UWORD code = msg->Code;
            UBYTE k;
            ReplyMsg((struct Message *)msg);

            if (cls == IDCMP_VANILLAKEY) {
                a3_key((UBYTE)code);
            } else if (cls == IDCMP_RAWKEY && !(code & 0x80)) {
                if (code == 0x59) run = FALSE;           /* F10 = quit */
                else if (map_raw(code, &k)) a3_key(k);
            }
        }

        a3_run_cycles(CYCLES_PER_FRAME);
        a3_render(fb);

#ifdef A3_NO_DOUBLE
        WriteChunkyPixels(win->RPort, 0, 0, FBW - 1, FBH - 1, fb, FBW);
#else
        for (y = 0; y < FBH; y++) {
            memcpy(out + (2 * y)     * OUTW, fb + y * FBW, FBW);
            memcpy(out + (2 * y + 1) * OUTW, fb + y * FBW, FBW);
        }
        WriteChunkyPixels(win->RPort, 0, 0, OUTW - 1, OUTH - 1, out, OUTW);
#endif
        WaitTOF();
    }

    CloseWindow(win);
    CloseScreen(scr);
    a3_shutdown();
    return 0;
}
