/*
 * a3video.c - Apple III 40-column text rendering and emulator interface
 *
 * The game writes screen codes directly to text page 1 ($0400-$07FF)
 * using the Apple II screen-hole row layout.  Bit 7 of a screen byte
 * selects the inverse form of the glyph (codes $80-$FF are the inverse
 * of $00-$7F); the 128 downloaded PETSCII glyphs come from a3font.c via
 * diskfont.library.
 *
 * 40 columns of 14 pixels fill the 560-pixel framebuffer: the 8x8 glyph
 * is drawn in the first 8 pixel columns, the remaining 6 are background
 * (matching the Apple III's 40-column character cell width).
 */

#include <string.h>
#include "a3.h"

#define VID_COLS 40
#define VID_ROWS 24
#define CELL_W  14                  /* A3_FBW / VID_COLS */
#define CELL_H   8

#define PEN_BG  0
#define PEN_FG  15

/* Apple II/III 40-column screen-hole row layout:
 *   row base = $0400 + (row / 8) * $28 + (row % 8) * $80
 */
static UWORD row_base(UWORD row)
{
    return (UWORD)(0x0400UL + (ULONG)(row / 8) * 0x28UL +
                   ((ULONG)(row % 8) << 7));
}

int a3_init(const char *disk0)
{
    (void)disk0;                    /* floppy loading is not implemented */

    if (!a3font_init()) return 0;
    cpu_reset();
    return 1;
}

void a3_shutdown(void)
{
    a3font_shutdown();
}

void a3_render(UBYTE *fb)
{
    UBYTE glyph[8];
    UWORD row;

    memset(fb, PEN_BG, (size_t)A3_FBW * A3_FBH);

    for (row = 0; row < VID_ROWS; row++) {
        UWORD base = row_base(row);
        UWORD col;

        for (col = 0; col < VID_COLS; col++) {
            UBYTE c = a3_read((UWORD)(base + col));
            BYTE  inverse = (BYTE)((c & 0x80) != 0);
            int gy, gx;

            a3font_glyph(c, glyph);       /* masks bit 7 itself */

            for (gy = 0; gy < 8; gy++) {
                UBYTE bits = inverse ? (UBYTE)~glyph[gy] : glyph[gy];
                UBYTE *dst = fb + (row * CELL_H + gy) * A3_FBW +
                             col * CELL_W;

                for (gx = 0; gx < 8; gx++) {
                    if (bits & (UBYTE)(0x80 >> gx))
                        dst[gx] = PEN_FG;
                }
            }
        }
    }
}
