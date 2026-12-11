/*
 * a3io.c - Apple III I/O: the two 6522 VIAs at $FFD0 (D) and $FFE0 (E),
 *          the keyboard KA port at $C000, timers and the IRQ line.
 *
 * Documented / taken from sources:
 *   - D VIA ($FFD0-$FFDF): port A = environment register ($FFDF = register 15),
 *                          port B = zero-page register ($FFD0 = register 0)
 *   - E VIA ($FFE0-$FFEF): port A = bank register ($FFEF = register 15)
 *   - Keyboard KA port at $C000: low 7 bits = ASCII, bit 7 = "data ready"
 *   - KB port at $C008 exists ("direct connect" keys + 8th key bit)
 *   - the 6522 register set itself (standard)
 *
 * Assumptions (verify!):
 *   - reading/writing $C010 clears the keyboard strobe, as on the Apple II
 *   - input pins read as 1 while their DDR bit is 0
 *   - both VIAs drive the same 6502 IRQ line
 *
 * TODO (not implemented yet, needs the Apple III Service Reference Manual):
 *   - KB port ($C008) contents, speaker, video soft switches, clock chip,
 *     serial port (ACIA), floppy controller, remaining I/O in $C000-$CFFF
 *   - what ports B (E VIA) / the unused bits of the D VIA are wired to
 *   - handshake lines CA1/CA2/CB1/CB2, shift register, PB7 timer output,
 *     T2 pulse-counting mode, exact timer reload timing (period N+2)
 */
#include "a3.h"

#define IFR_T1 0x40
#define IFR_T2 0x20

typedef struct {
    UBYTE orb, ora, ddrb, ddra;
    UWORD t1c, t1l, t2c;
    UBYTE t2ll;
    UBYTE acr, pcr, ifr, ier, sr;      /* ifr/ier hold bits 0-6 only */
    int   t1run, t2run;
} Via;

static Via via[2];                      /* 0 = D VIA, 1 = E VIA */

/* ---- keyboard (KA port) ---- */
static UBYTE kq[16];
static int   kq_head, kq_tail;
static UBYTE kbd_latch;                 /* bit 7 = data ready */

static void kb_next(void)
{
    if (kq_head != kq_tail) {
        kbd_latch = (UBYTE)(0x80 | kq[kq_head]);
        kq_head = (kq_head + 1) & 15;
    }
}

void a3_key(UBYTE ascii)
{
    int nt = (kq_tail + 1) & 15;
    if (nt == kq_head) return;          /* queue full: drop the key */
    kq[kq_tail] = (UBYTE)(ascii & 0x7F);
    kq_tail = nt;
    if (!(kbd_latch & 0x80)) kb_next();
}

static void kb_clear(void)
{
    kbd_latch &= 0x7F;
    kb_next();
}

UBYTE a3_io_read(UWORD addr)
{
    switch (addr) {
    case 0xC000: return kbd_latch;
    case 0xC008: return 0;              /* TODO: KB port */
    case 0xC010: kb_clear(); return 0;  /* assumption: strobe clear */
    }
    return 0;                           /* TODO: remaining I/O */
}

void a3_io_write(UWORD addr, UBYTE v)
{
    (void)v;
    if (addr == 0xC010) kb_clear();     /* assumption */
}

/* ---- ports: the three Apple III registers live in a3mem.c ---- */
static int special_port(int w, int port_a, UWORD *regaddr)
{
    if (w == 0 && !port_a) { *regaddr = 0xFFD0; return 1; }  /* zero page   */
    if (w == 0 &&  port_a) { *regaddr = 0xFFDF; return 1; }  /* environment */
    if (w == 1 &&  port_a) { *regaddr = 0xFFEF; return 1; }  /* bank        */
    return 0;
}

static UBYTE port_read(int w, int port_a)
{
    Via *v = &via[w];
    UWORD ra;
    UBYTE or_, ddr;

    if (special_port(w, port_a, &ra)) return a3_reg_get(ra);
    or_ = port_a ? v->ora : v->orb;
    ddr = port_a ? v->ddra : v->ddrb;
    return (UBYTE)((or_ & ddr) | (UBYTE)~ddr);   /* inputs assumed high */
}

static void port_write(int w, int port_a, UBYTE val)
{
    Via *v = &via[w];
    UWORD ra;
    UBYTE cur, ddr;

    if (port_a) v->ora = val; else v->orb = val;
    if (special_port(w, port_a, &ra)) {
        ddr = port_a ? v->ddra : v->ddrb;
        cur = a3_reg_get(ra);
        a3_reg_set(ra, (UBYTE)((cur & ~ddr) | (val & ddr)));
    }
}

/* ---- 6522 registers ---- */
static UBYTE via_read(int w, int r)
{
    Via *v = &via[w];
    switch (r) {
    case 0:  return port_read(w, 0);
    case 1:
    case 15: return port_read(w, 1);
    case 2:  return v->ddrb;
    case 3:  return v->ddra;
    case 4:  v->ifr &= (UBYTE)~IFR_T1; return (UBYTE)(v->t1c & 0xFF);
    case 5:  return (UBYTE)(v->t1c >> 8);
    case 6:  return (UBYTE)(v->t1l & 0xFF);
    case 7:  return (UBYTE)(v->t1l >> 8);
    case 8:  v->ifr &= (UBYTE)~IFR_T2; return (UBYTE)(v->t2c & 0xFF);
    case 9:  return (UBYTE)(v->t2c >> 8);
    case 10: return v->sr;
    case 11: return v->acr;
    case 12: return v->pcr;
    case 13: return (UBYTE)(v->ifr | ((v->ifr & v->ier & 0x7F) ? 0x80 : 0));
    case 14: return (UBYTE)(v->ier | 0x80);
    }
    return 0;
}

static void via_write(int w, int r, UBYTE d)
{
    Via *v = &via[w];
    switch (r) {
    case 0:  port_write(w, 0, d); break;
    case 1:
    case 15: port_write(w, 1, d); break;
    case 2:  v->ddrb = d; break;
    case 3:  v->ddra = d; break;
    case 4:
    case 6:  v->t1l = (UWORD)((v->t1l & 0xFF00) | d); break;
    case 5:  v->t1l = (UWORD)((v->t1l & 0x00FF) | (d << 8));
             v->t1c = v->t1l; v->ifr &= (UBYTE)~IFR_T1; v->t1run = 1; break;
    case 7:  v->t1l = (UWORD)((v->t1l & 0x00FF) | (d << 8));
             v->ifr &= (UBYTE)~IFR_T1; break;
    case 8:  v->t2ll = d; break;
    case 9:  v->t2c = (UWORD)(v->t2ll | (d << 8));
             v->ifr &= (UBYTE)~IFR_T2; v->t2run = 1; break;
    case 10: v->sr = d; break;
    case 11: v->acr = d; break;
    case 12: v->pcr = d; break;
    case 13: v->ifr &= (UBYTE)~(d & 0x7F); break;
    case 14: if (d & 0x80) v->ier |= (UBYTE)(d & 0x7F);
             else          v->ier &= (UBYTE)~(d & 0x7F);
             break;
    }
}

UBYTE a3_via_read(UWORD addr)            { return via_read(addr < 0xFFE0 ? 0 : 1, addr & 0x0F); }
void  a3_via_write(UWORD addr, UBYTE d)  { via_write(addr < 0xFFE0 ? 0 : 1, addr & 0x0F, d); }

/* ---- timers and IRQ ---- */
static void t1_tick(Via *v, ULONG n)
{
    if (v->t1run) {
        while (n > v->t1c) {
            n -= (ULONG)v->t1c + 1;
            v->ifr |= IFR_T1;
            if (v->acr & 0x40) {         /* free-running: reload from latch */
                v->t1c = v->t1l;
                if (n) n--;              /* approximates the N+2 period */
            } else {                     /* one-shot: stop, counter wraps */
                v->t1run = 0;
                v->t1c = (UWORD)(0xFFFF - n);
                return;
            }
        }
    }
    v->t1c = (UWORD)(v->t1c - n);
}

static void t2_tick(Via *v, ULONG n)
{
    if (v->t2run && n > v->t2c) {
        v->ifr |= IFR_T2;
        v->t2run = 0;
        v->t2c = (UWORD)(0xFFFF - (n - ((ULONG)v->t2c + 1)));
        return;
    }
    v->t2c = (UWORD)(v->t2c - n);
}

void a3_io_tick(ULONG n)
{
    int i, irq = 0;
    for (i = 0; i < 2; i++) {
        t1_tick(&via[i], n);
        t2_tick(&via[i], n);
        if (via[i].ifr & via[i].ier & 0x7F) irq = 1;
    }
    cpu_set_irq(irq);
}

/* runs the CPU for n cycles, ticking the I/O devices after every instruction */
void a3_run_cycles(ULONG n)
{
    while (n) {
        ULONG c = cpu_step();
        a3_io_tick(c);
        n = (c >= n) ? 0 : n - c;
    }
}
