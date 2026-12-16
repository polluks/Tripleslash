/*
 * cpu6502.c - NMOS 6502 (documented opcodes only), plain C89, vbcc-friendly.
 *
 * Apple III hooks: zero-page accesses (a3_zp_*), stack (a3_stack_*) and
 * (zp),Y (a3_ind_*) go through a3mem.c; everything else uses a3_read/a3_write.
 * Cycles: base counts plus page-crossing penalties for reads and branches;
 * RMW cycles without the dummy write. Unknown opcodes = 2-cycle NOP.
 * Untested - verify against a test suite (e.g. Klaus Dormann's).
 */
#include "a3.h"

#define FC 0x01
#define FZ 0x02
#define FI 0x04
#define FD 0x08
#define FB 0x10
#define FU 0x20
#define FV 0x40
#define FN 0x80

static UBYTE A, X, Y, S, P;
static UWORD PC;
static int irq_line, nmi_flag;

enum { K_BUS, K_ZP, K_IND };
static int   kind;
static UWORD ea;
static UBYTE ezp, ey;
static ULONG cyc;

enum { M_IMM, M_ZP, M_ZPX, M_ZPY, M_ABS, M_ABSX, M_ABSY, M_INDX, M_INDY };
/* cycles per mode for: read, write, read-modify-write */
static const UBYTE cyc_tab[9][3] = {
    {2,2,2}, {3,3,5}, {4,4,6}, {4,4,6}, {4,4,6},
    {4,5,7}, {4,5,7}, {6,6,8}, {5,6,8}
};

static UBYTE fetch(void) { return a3_read(PC++); }

static UWORD fetch16(void)
{
    UWORD lo, hi;
    lo = fetch();
    hi = fetch();
    return (UWORD)(lo | (hi << 8));
}

static UWORD zp16(UBYTE z)
{
    UWORD lo, hi;
    lo = a3_zp_read(z);
    hi = a3_zp_read((UBYTE)(z + 1));
    return (UWORD)(lo | (hi << 8));
}

static void addr(int mode, int t)
{
    UWORD base;
    UBYTE z;
    int cross = 0;

    kind = K_BUS;
    switch (mode) {
    case M_IMM:  ea = PC++; break;
    case M_ZP:   kind = K_ZP; ea = fetch(); break;
    case M_ZPX:  kind = K_ZP; ea = (UBYTE)(fetch() + X); break;
    case M_ZPY:  kind = K_ZP; ea = (UBYTE)(fetch() + Y); break;
    case M_ABS:  ea = fetch16(); break;
    case M_ABSX: base = fetch16(); ea = (UWORD)(base + X);
                 cross = ((base & 0xFF) + X) > 0xFF; break;
    case M_ABSY: base = fetch16(); ea = (UWORD)(base + Y);
                 cross = ((base & 0xFF) + Y) > 0xFF; break;
    case M_INDX: z = (UBYTE)(fetch() + X); kind = K_IND; ezp = z; ey = 0; break;
    case M_INDY: kind = K_IND; ezp = fetch(); ey = Y;
                 base = zp16(ezp);
                 cross = ((base & 0xFF) + Y) > 0xFF; break;
    }
    cyc += cyc_tab[mode][t] + ((t == 0 && cross) ? 1 : 0);
}

static UBYTE mr(void)
{
    if (kind == K_ZP)  return a3_zp_read((UBYTE)ea);
    if (kind == K_IND) return a3_ind_read(ezp, ey);
    return a3_read(ea);
}

static void mw(UBYTE v)
{
    if (kind == K_ZP)       a3_zp_write((UBYTE)ea, v);
    else if (kind == K_IND) a3_ind_write(ezp, ey, v);
    else                    a3_write(ea, v);
}

static void push(UBYTE v) { a3_stack_write(S--, v); }
static UBYTE pull(void)   { return a3_stack_read(++S); }

static void nz(UBYTE v)
{
    P = (UBYTE)((P & ~(FN | FZ)) | (v & FN) | (v ? 0 : FZ));
}

/* ---- ALU ---- */
static void adc_bin(UBYTE v)
{
    UWORD s = (UWORD)(A + v + (P & FC));
    P = (UBYTE)((P & ~(FC | FV)) | (s > 0xFF ? FC : 0)
              | (((~(A ^ v)) & (A ^ s) & 0x80) ? FV : 0));
    A = (UBYTE)s;
    nz(A);
}

static void adc(UBYTE v)
{
    int c, al, t;
    UBYTE a0;

    if (!(P & FD)) { adc_bin(v); return; }
    c = P & FC;
    a0 = A;
    al = (a0 & 0x0F) + (v & 0x0F) + c;
    if (al >= 0x0A) al = ((al + 6) & 0x0F) + 0x10;
    t = (a0 & 0xF0) + (v & 0xF0) + al;
    /* Z from the binary result, N/V from the intermediate result (NMOS) */
    P = (UBYTE)(P & ~(FZ | FN | FV | FC));
    if (((a0 + v + c) & 0xFF) == 0) P |= FZ;
    if (t & 0x80) P |= FN;
    if ((~(a0 ^ v)) & (a0 ^ t) & 0x80) P |= FV;
    if (t >= 0xA0) t += 0x60;
    if (t >= 0x100) P |= FC;
    A = (UBYTE)t;
}

static void sbc(UBYTE v)
{
    int c, al, t;
    UBYTE a0;

    c = P & FC;
    a0 = A;
    adc_bin((UBYTE)(v ^ 0xFF));          /* flags as in binary mode */
    if (P & FD) {
        al = (a0 & 0x0F) - (v & 0x0F) + c - 1;
        if (al < 0) al = ((al - 6) & 0x0F) - 0x10;
        t = (a0 & 0xF0) - (v & 0xF0) + al;
        if (t < 0) t -= 0x60;
        A = (UBYTE)t;
    }
}

static void cmp(UBYTE r, UBYTE v)
{
    P = (UBYTE)((P & ~FC) | (r >= v ? FC : 0));
    nz((UBYTE)(r - v));
}

static UBYTE asl(UBYTE v) { P = (UBYTE)((P & ~FC) | (v >> 7)); v <<= 1; nz(v); return v; }
static UBYTE lsr(UBYTE v) { P = (UBYTE)((P & ~FC) | (v & 1));  v >>= 1; nz(v); return v; }
static UBYTE rol(UBYTE v)
{
    int c = P & FC;
    P = (UBYTE)((P & ~FC) | (v >> 7));
    v = (UBYTE)((v << 1) | c);
    nz(v);
    return v;
}
static UBYTE ror(UBYTE v)
{
    int c = P & FC;
    P = (UBYTE)((P & ~FC) | (v & 1));
    v = (UBYTE)((v >> 1) | (c << 7));
    nz(v);
    return v;
}
static UBYTE inc(UBYTE v) { v++; nz(v); return v; }
static UBYTE dec(UBYTE v) { v--; nz(v); return v; }

static void branch(int cond)
{
    signed char rel = (signed char)fetch();
    UWORD np;
    cyc += 2;
    if (cond) {
        cyc++;
        np = (UWORD)(PC + rel);
        if ((np ^ PC) & 0xFF00) cyc++;
        PC = np;
    }
}

static void interrupt(UWORD vec, int brk)
{
    UWORD lo, hi;
    push((UBYTE)(PC >> 8));
    push((UBYTE)(PC & 0xFF));
    push((UBYTE)((P & ~FB) | FU | (brk ? FB : 0)));
    P |= FI;
    lo = a3_read(vec);
    hi = a3_read((UWORD)(vec + 1));
    PC = (UWORD)(lo | (hi << 8));
}

/* ---- decoder macros ---- */
#define OP_R(opc, mode, stmt)  case opc: addr(mode, 0); v = mr(); stmt; break;
#define OP_W(opc, mode, expr)  case opc: addr(mode, 1); mw(expr); break;
#define OP_M(opc, mode, fn)    case opc: addr(mode, 2); mw(fn(mr())); break;
#define BR(opc, cond)          case opc: branch(cond); break;
#define ALU8(i, z, zx, ab, abx, aby, ix, iy, stmt) \
    OP_R(i,   M_IMM,  stmt) OP_R(z,   M_ZP,   stmt) OP_R(zx,  M_ZPX,  stmt) \
    OP_R(ab,  M_ABS,  stmt) OP_R(abx, M_ABSX, stmt) OP_R(aby, M_ABSY, stmt) \
    OP_R(ix,  M_INDX, stmt) OP_R(iy,  M_INDY, stmt)

void cpu_reset(void)
{
    UWORD lo, hi;
    A = X = Y = 0;
    S = 0xFD;
    P = FI | FU;
    irq_line = 0;
    nmi_flag = 0;
    lo = a3_read(0xFFFC);
    hi = a3_read(0xFFFD);
    PC = (UWORD)(lo | (hi << 8));
}

void cpu_set_irq(int level) { irq_line = level; }
void cpu_nmi(void)          { nmi_flag = 1; }

ULONG cpu_step(void)
{
    UBYTE op, v;
    UWORD t, lo, hi;

    cyc = 0;
    if (nmi_flag) { nmi_flag = 0; interrupt(0xFFFA, 0); return 7; }
    if (irq_line && !(P & FI)) { interrupt(0xFFFE, 0); return 7; }

    op = fetch();
    switch (op) {
    /* loads */
    ALU8(0xA9,0xA5,0xB5,0xAD,0xBD,0xB9,0xA1,0xB1, A = v; nz(A);)
    OP_R(0xA2, M_IMM, X = v; nz(X);) OP_R(0xA6, M_ZP,  X = v; nz(X);)
    OP_R(0xB6, M_ZPY, X = v; nz(X);) OP_R(0xAE, M_ABS, X = v; nz(X);)
    OP_R(0xBE, M_ABSY, X = v; nz(X);)
    OP_R(0xA0, M_IMM, Y = v; nz(Y);) OP_R(0xA4, M_ZP,  Y = v; nz(Y);)
    OP_R(0xB4, M_ZPX, Y = v; nz(Y);) OP_R(0xAC, M_ABS, Y = v; nz(Y);)
    OP_R(0xBC, M_ABSX, Y = v; nz(Y);)
    /* stores */
    OP_W(0x85, M_ZP, A) OP_W(0x95, M_ZPX, A) OP_W(0x8D, M_ABS, A)
    OP_W(0x9D, M_ABSX, A) OP_W(0x99, M_ABSY, A)
    OP_W(0x81, M_INDX, A) OP_W(0x91, M_INDY, A)
    OP_W(0x86, M_ZP, X) OP_W(0x96, M_ZPY, X) OP_W(0x8E, M_ABS, X)
    OP_W(0x84, M_ZP, Y) OP_W(0x94, M_ZPX, Y) OP_W(0x8C, M_ABS, Y)
    /* logic and arithmetic */
    ALU8(0x09,0x05,0x15,0x0D,0x1D,0x19,0x01,0x11, A |= v; nz(A);)
    ALU8(0x29,0x25,0x35,0x2D,0x3D,0x39,0x21,0x31, A &= v; nz(A);)
    ALU8(0x49,0x45,0x55,0x4D,0x5D,0x59,0x41,0x51, A ^= v; nz(A);)
    ALU8(0x69,0x65,0x75,0x6D,0x7D,0x79,0x61,0x71, adc(v);)
    ALU8(0xE9,0xE5,0xF5,0xED,0xFD,0xF9,0xE1,0xF1, sbc(v);)
    ALU8(0xC9,0xC5,0xD5,0xCD,0xDD,0xD9,0xC1,0xD1, cmp(A, v);)
    OP_R(0xE0, M_IMM, cmp(X, v);) OP_R(0xE4, M_ZP, cmp(X, v);) OP_R(0xEC, M_ABS, cmp(X, v);)
    OP_R(0xC0, M_IMM, cmp(Y, v);) OP_R(0xC4, M_ZP, cmp(Y, v);) OP_R(0xCC, M_ABS, cmp(Y, v);)
    OP_R(0x24, M_ZP,  P = (UBYTE)((P & ~(FZ|FN|FV)) | ((A & v) ? 0 : FZ) | (v & (FN|FV)));)
    OP_R(0x2C, M_ABS, P = (UBYTE)((P & ~(FZ|FN|FV)) | ((A & v) ? 0 : FZ) | (v & (FN|FV)));)
    /* shifts, increment, decrement in memory */
    OP_M(0x06, M_ZP, asl) OP_M(0x16, M_ZPX, asl) OP_M(0x0E, M_ABS, asl) OP_M(0x1E, M_ABSX, asl)
    OP_M(0x46, M_ZP, lsr) OP_M(0x56, M_ZPX, lsr) OP_M(0x4E, M_ABS, lsr) OP_M(0x5E, M_ABSX, lsr)
    OP_M(0x26, M_ZP, rol) OP_M(0x36, M_ZPX, rol) OP_M(0x2E, M_ABS, rol) OP_M(0x3E, M_ABSX, rol)
    OP_M(0x66, M_ZP, ror) OP_M(0x76, M_ZPX, ror) OP_M(0x6E, M_ABS, ror) OP_M(0x7E, M_ABSX, ror)
    OP_M(0xE6, M_ZP, inc) OP_M(0xF6, M_ZPX, inc) OP_M(0xEE, M_ABS, inc) OP_M(0xFE, M_ABSX, inc)
    OP_M(0xC6, M_ZP, dec) OP_M(0xD6, M_ZPX, dec) OP_M(0xCE, M_ABS, dec) OP_M(0xDE, M_ABSX, dec)
    /* accumulator shifts */
    case 0x0A: A = asl(A); cyc = 2; break;
    case 0x4A: A = lsr(A); cyc = 2; break;
    case 0x2A: A = rol(A); cyc = 2; break;
    case 0x6A: A = ror(A); cyc = 2; break;
    /* registers */
    case 0xE8: X++; nz(X); cyc = 2; break;
    case 0xC8: Y++; nz(Y); cyc = 2; break;
    case 0xCA: X--; nz(X); cyc = 2; break;
    case 0x88: Y--; nz(Y); cyc = 2; break;
    case 0xAA: X = A; nz(X); cyc = 2; break;
    case 0xA8: Y = A; nz(Y); cyc = 2; break;
    case 0x8A: A = X; nz(A); cyc = 2; break;
    case 0x98: A = Y; nz(A); cyc = 2; break;
    case 0xBA: X = S; nz(X); cyc = 2; break;
    case 0x9A: S = X; cyc = 2; break;
    /* Stack */
    case 0x48: push(A); cyc = 3; break;
    case 0x68: A = pull(); nz(A); cyc = 4; break;
    case 0x08: push((UBYTE)(P | FB | FU)); cyc = 3; break;
    case 0x28: P = (UBYTE)((pull() & ~FB) | FU); cyc = 4; break;
    /* flags */
    case 0x18: P &= (UBYTE)~FC; cyc = 2; break;
    case 0x38: P |= FC; cyc = 2; break;
    case 0x58: P &= (UBYTE)~FI; cyc = 2; break;
    case 0x78: P |= FI; cyc = 2; break;
    case 0xB8: P &= (UBYTE)~FV; cyc = 2; break;
    case 0xD8: P &= (UBYTE)~FD; cyc = 2; break;
    case 0xF8: P |= FD; cyc = 2; break;
    /* jumps and branches */
    BR(0x10, !(P & FN)) BR(0x30, (P & FN)) BR(0x50, !(P & FV)) BR(0x70, (P & FV))
    BR(0x90, !(P & FC)) BR(0xB0, (P & FC)) BR(0xD0, !(P & FZ)) BR(0xF0, (P & FZ))
    case 0x4C: PC = fetch16(); cyc = 3; break;
    case 0x6C:
        t = fetch16();
        lo = a3_read(t);
        hi = a3_read((UWORD)((t & 0xFF00) | ((t + 1) & 0x00FF)));   /* JMP ($xxFF) page-wrap bug */
        PC = (UWORD)(lo | (hi << 8));
        cyc = 5;
        break;
    case 0x20:
        t = fetch16();
        PC--;
        push((UBYTE)(PC >> 8));
        push((UBYTE)(PC & 0xFF));
        PC = t;
        cyc = 6;
        break;
    case 0x60:
        lo = pull();
        hi = pull();
        PC = (UWORD)((lo | (hi << 8)) + 1);
        cyc = 6;
        break;
    case 0x40:
        P = (UBYTE)((pull() & ~FB) | FU);
        lo = pull();
        hi = pull();
        PC = (UWORD)(lo | (hi << 8));
        cyc = 6;
        break;
    case 0x00: PC++; interrupt(0xFFFE, 1); cyc = 7; break;
    case 0xEA: cyc = 2; break;
    default:   cyc = 2; break;     /* undocumented opcodes as NOP */
    }
    return cyc;
}

/* runs at least n cycles and returns the cycles actually used */
ULONG cpu_run(ULONG n)
{
    ULONG done = 0;
    while (done < n) done += cpu_step();
    return done;
}
