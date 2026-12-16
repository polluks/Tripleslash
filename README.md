# Tripleslash

Apple III (Apple ///) emulator for AmigaOS 3 / AmigaOS 4 / MorphOS, written in plain C
(no C++, no SDL, no CGX), aimed at vbcc (`+aos68k`). Purpose: testing
[PETSCIIRobots-III](https://github.com/polluks/PETSCIIRobots-III) under SOS.

**Status: early work in progress. The core, memory, I/O, font and video modules
compile cleanly and the emulator links; disk images are not loaded yet.**

## Files

| File | Content |
|------|---------|
| `a3.h` | Shared interfaces |
| `cpu6502.c` | NMOS 6502 core with Apple III hooks (zero page, stack, `(zp),Y`) |
| `a3mem.c` | Banking, zero-page/environment/bank registers, extended addressing (`(zp,X)`/`(zp),Y`) |
| `a3io.c` | Two 6522 VIAs, keyboard KA port, timers, IRQ |
| `a3font.c` | PETSCII 8x8 font registered via `diskfont.library` (`AddFont`/`OpenDiskFont`) |
| `a3video.c` | 40-column text rendering, `a3_init`/`a3_render`/`a3_shutdown` |
| `amiga_main.c` | Amiga platform layer (graphics.library + diskfont.library, `WriteChunkyPixels`) |

## Build switches (`amiga_main.c`)

- `A3_MANUAL_LIBS` - open intuition/graphics by hand (build without `-lauto`)
- `A3_NO_DOUBLE` - 560x192 output without line doubling (useful on 68k)

## Not implemented yet

- ROM loading and full `a3_init` setup (the CPU core and 40-column text renderer work)
- Floppy controller and disk images
- Most of the I/O area `$C000-$CFFF` (KB port, speaker, soft switches, clock, ACIA)
- See the TODO lists at the top of `a3mem.c` and `a3io.c` for unverified details

## References

- apple3.org documentation (memory banking, extended addressing)
- Apple III Service Reference Manual
