#ifndef A3_H
#define A3_H

#include <exec/types.h>

/* Chunky framebuffer shared by the platform layer and a3_render(). */
#define A3_FBW 560
#define A3_FBH 192

/* ---- a3mem.c: memory, banking, zero-page register, extended addressing ---- */
UBYTE a3_read(UWORD addr);                 /* plain bus access */
void  a3_write(UWORD addr, UBYTE v);
UBYTE a3_zp_read(UBYTE zp);                /* zero-page access (relocated via $FFD0) */
void  a3_zp_write(UBYTE zp, UBYTE v);
UBYTE a3_stack_read(UBYTE sp);             /* stack access (primary $0100 or next to the ZP) */
void  a3_stack_write(UBYTE sp, UBYTE v);
UBYTE a3_ind_read(UBYTE zp, UBYTE y);      /* (zp),Y including Xbyte extension */
void  a3_ind_write(UBYTE zp, UBYTE y, UBYTE v);

/* ---- a3io.c (still to be written): I/O area $C000-$CFFF and VIAs $FFD0-$FFEF ---- */
UBYTE a3_io_read(UWORD addr);
void  a3_io_write(UWORD addr, UBYTE v);
UBYTE a3_via_read(UWORD addr);             /* uses the a3mem registers for $FFD0/$FFDF/$FFEF */
void  a3_via_write(UWORD addr, UBYTE v);
void  a3_io_tick(ULONG cycles);            /* advances VIA timers, drives the IRQ line */

/* register access between a3mem.c and a3io.c: $FFD0 (ZP), $FFDF (env), $FFEF (bank) */
UBYTE a3_reg_get(UWORD addr);
void  a3_reg_set(UWORD addr, UBYTE v);

/* ---- cpu6502.c ---- */
void  cpu_reset(void);
void  cpu_set_irq(int level);              /* IRQ line (level) */
void  cpu_nmi(void);
ULONG cpu_step(void);                      /* one instruction, returns its cycles */
ULONG cpu_run(ULONG cycles);               /* returns the cycles actually used */

/* ---- a3font.c: PETSCII font via diskfont.library ---- */
int   a3font_init(void);               /* registers + opens the font via diskfont.library */
void  a3font_shutdown(void);
void  a3font_glyph(UBYTE code, UBYTE rows[8]);   /* fetch an 8x8 glyph (MSB = left) */

/* ---- emulator interface for the platform layer ---- */
int   a3_init(const char *disk0);          /* 0 = failure */
void  a3_run_cycles(ULONG cycles);
void  a3_key(UBYTE ascii);                 /* Apple III key code */
void  a3_render(UBYTE *fb);                /* 560x192, one byte per pixel, pen 0-15 */
void  a3_shutdown(void);

#endif
