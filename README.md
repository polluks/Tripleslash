# Tripleslash

Apple III (Apple ///) emulator for AmigaOS 3 / AmigaOS 4 / MorphOS, written in plain C
(no C++, no SDL, no CGX), aimed at vbcc (`+aos68k`). Purpose: testing
[PETSCIIRobots-III](https://github.com/polluks/PETSCIIRobots-III) under SOS.

**Status: early work in progress. Nothing here has been compiled or tested yet.**

## Files

| File | Content |
|------|---------|
| `a3.h` | Shared interfaces |
| `cpu6502.c` | NMOS 6502 core with Apple III hooks (zero page, stack, `(zp),Y`) |
| `a3mem.c` | Banking, zero-page/environment/bank registers, extended addressing |
| `a3io.c` | Two 6522 VIAs, keyboard KA port, timers, IRQ |
| `amiga_main.c` | Amiga platform layer (graphics.library only, `WriteChunkyPixels`) |

## Build switches (`amiga_main.c`)

- `A3_MANUAL_LIBS` - open intuition/graphics by hand (build without `-lauto`)
- `A3_NO_DOUBLE` - 560x192 output without line doubling (useful on 68k)

## Not implemented yet

- Video rendering (`a3_render`), ROM loading and `a3_init`/`a3_shutdown`
- Floppy controller and disk images
- Most of the I/O area `$C000-$CFFF` (KB port, speaker, soft switches, clock, ACIA)
- See the TODO lists at the top of `a3mem.c` and `a3io.c` for unverified details

## References

- apple3.org documentation (memory banking, extended addressing)
- Apple III Service Reference Manual
