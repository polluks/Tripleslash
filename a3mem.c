/*
 * a3mem.c - Apple III: memory, bank register, zero-page register,
 *           environment register, extended addressing.
 *
 * Documented (apple3.org / Apple /// Service Reference):
 *   $FFD0 zero-page register   $FFDF environment register   $FFEF bank register
 *   The bank register (low 4 bits) selects the 32K bank in $2000-$9FFF.
 *   Env bit 2 set: stack at $0100, otherwise next to the zero page (ZP xor 1).
 *   Env bit 3: write protection for RAM in $C000-$FFFF.
 *   Env bit 6 set: I/O visible in $C000-$CFFF, otherwise RAM.
 *   Extended addressing for (zp,X)/(zp),Y with ZP register $18-$1F;
 *   the Xbyte is the sister byte of the pointer high byte (address xor $0C00),
 *   active for Xbyte $80-$8F.
 *
 * TODO (verify against a reference, e.g. apple3.zig from zig65 or MAME apple3):
 *   - ROM overlay (env bit 1) and reset behaviour
 *   - bits 5/7 of the environment register (video, speed)
 *   - read/write side effects of the VIAs
 */
#include <string.h>
#include "a3.h"

#define ZP_REG    0xFFD0
#define ENV_REG   0xFFDF
#define BANK_REG  0xFFEF

#define ENV_ROM1       0x02
#define ENV_STACK_PRI  0x04
#define ENV_WPROT      0x08
#define ENV_IO         0x40

static UBYTE sbank_lo[0x2000];       /* $0000-$1FFF */
static UBYTE sbank_hi[0x6000];       /* $A000-$FFFF */
static UBYTE ram[16UL * 0x8000UL];   /* up to 16 bank windows of 32K each */
static UBYTE via_ram[0x20];          /* RAM hidden below $FFD0-$FFEF (Xbyte $8F) */

static UBYTE zpreg   = 0x00;
static UBYTE envreg  = ENV_STACK_PRI | ENV_IO;   /* TODO: real reset value */
static UBYTE bankreg = 0x00;

/* access to the three registers (called from a3io.c for the VIA ports) */
UBYTE a3_reg_get(UWORD addr)
{
    switch (addr) {
    case ZP_REG:   return zpreg;
    case ENV_REG:  return envreg;
    case BANK_REG: return bankreg;
    }
    return 0xFF;
}

void a3_reg_set(UWORD addr, UBYTE v)
{
    switch (addr) {
    case ZP_REG:   zpreg   = v; break;
    case ENV_REG:  envreg  = v; break;
    case BANK_REG: bankreg = v; break;
    }
}

static UBYTE *user_win(UWORD a)
{
    return &ram[((ULONG)(bankreg & 0x0F) << 15) + (a - 0x2000)];
}

UBYTE a3_read(UWORD a)
{
    /* The zero-page register redirects every $00xx access, not just ZP opcodes. */
    if (a < 0x0100) return sbank_lo[((UWORD)(zpreg & 0x1F) << 8) | a];
    if (a < 0x2000) return sbank_lo[a];
    if (a < 0xA000) return *user_win(a);
    if (a >= 0xFFD0 && a <= 0xFFEF) return a3_via_read(a);
    if (a >= 0xC000 && a < 0xD000 && (envreg & ENV_IO)) return a3_io_read(a);
    /* TODO: hook in the ROM overlay (env bit 1) here */
    return sbank_hi[a - 0xA000];
}

void a3_write(UWORD a, UBYTE v)
{
    if (a < 0x0100) { sbank_lo[((UWORD)(zpreg & 0x1F) << 8) | a] = v; return; }
    if (a < 0x2000) { sbank_lo[a] = v; return; }
    if (a < 0xA000) { *user_win(a) = v; return; }
    if (a >= 0xFFD0 && a <= 0xFFEF) { a3_via_write(a, v); return; }
    if (a >= 0xC000 && a < 0xD000 && (envreg & ENV_IO)) { a3_io_write(a, v); return; }
    if (a >= 0xC000 && (envreg & ENV_WPROT)) return;
    sbank_hi[a - 0xA000] = v;
}

/* ---- zero page and stack (always in the lower system bank) ---- */
UBYTE a3_zp_read (UBYTE zp)           { return sbank_lo[((UWORD)(zpreg & 0x1F) << 8) | zp]; }
void  a3_zp_write(UBYTE zp, UBYTE v)  { sbank_lo[((UWORD)(zpreg & 0x1F) << 8) | zp] = v; }

static UWORD stack_base(void)
{
    if (envreg & ENV_STACK_PRI) return 0x0100;
    return (UWORD)((zpreg ^ 0x01) & 0x1F) << 8;
}
UBYTE a3_stack_read (UBYTE sp)          { return sbank_lo[stack_base() | sp]; }
void  a3_stack_write(UBYTE sp, UBYTE v) { sbank_lo[stack_base() | sp] = v; }

/* ---- (zp),Y with extended addressing ---- */

/* Return the X-byte for a pointer at zero-page offset zp, or 0 if there is
 * no extended addressing.  The X-byte is the "sister" byte fetched from the
 * address of the pointer's high byte XOR $0C00. */
static UBYTE ind_xbyte(UBYTE zp)
{
    UBYTE xb;
    if (zpreg < 0x18 || zpreg > 0x1F) return 0;
    xb = sbank_lo[((UWORD)((zpreg ^ 0x0C) & 0x1F) << 8) | (UBYTE)(zp + 1)];
    return (UBYTE)((xb >= 0x80 && xb <= 0x8F) ? xb : 0);
}

/* Address an extended access.  Xbyte $8x maps two consecutive 32K banks into
 * the 6502 address space: bank n below $8000, bank n+1 above it.  Xbyte $8F
 * is special: the normal map with bank 0, plus the RAM under the VIA regs. */
static UBYTE *ext_ptr(UBYTE n, UWORD ea)
{
    if (ea < 0x0100)   /* the zero-page anomaly also applies here */
        return &sbank_lo[((UWORD)(zpreg & 0x1F) << 8) | ea];
    if (n == 0x0F) {
        if (ea < 0x2000) return &sbank_lo[ea];
        if (ea < 0xA000) return &ram[ea - 0x2000];        /* bank 0 */
        if (ea >= 0xFFD0 && ea <= 0xFFEF)
            return &via_ram[ea - 0xFFD0];
        return &sbank_hi[ea - 0xA000];
    }
    if (ea < 0x8000) return &ram[((ULONG)n << 15) + ea];
    return &ram[((ULONG)(n + 1) << 15) + (ea - 0x8000)];
}

static UBYTE *ind_ext(UBYTE zp, UWORD ea)    /* NULL = plain access */
{
    UBYTE xb = ind_xbyte(zp);
    if (!xb) return NULL;
    return ext_ptr((UBYTE)(xb & 0x0F), ea);
}

static UWORD ind_base(UBYTE zp)
{
    return (UWORD)(a3_zp_read(zp) | (a3_zp_read((UBYTE)(zp + 1)) << 8));
}

UBYTE a3_ind_read(UBYTE zp, UBYTE y)
{
    UWORD ea = (UWORD)(ind_base(zp) + y);
    UBYTE *p = ind_ext(zp, ea);
    return p ? *p : a3_read(ea);
}

void a3_ind_write(UBYTE zp, UBYTE y, UBYTE v)
{
    UWORD ea = (UWORD)(ind_base(zp) + y);
    UBYTE *p = ind_ext(zp, ea);
    if (p) *p = v; else a3_write(ea, v);
}
