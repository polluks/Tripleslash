# Tripleslash - Apple III emulator for AmigaOS / MorphOS
#
# Toolchains:
#   make                     auto-detect (m68k-amigaos-gcc first, then vbcc)
#   make TOOLCHAIN=gcc       Bebbo m68k-amigaos-gcc (libnix)
#   make TOOLCHAIN=vbcc      vbcc +aos68k
#
# Build switches (same names as in amiga_main.c):
#   make A3_MANUAL_LIBS=1    open intuition/graphics by hand, no auto libs
#   make A3_NO_DOUBLE=1      560x192 output, no line doubling (faster on 68k)
#   make DEBUG=1             unoptimised build
#
# Examples:
#   make A3_NO_DOUBLE=1
#   make TOOLCHAIN=vbcc A3_MANUAL_LIBS=1 A3_NO_DOUBLE=1
#
# Note: the platform functions a3_init(), a3_render() and a3_shutdown() are
# still marked TODO in the README, so the link step will fail until they are
# implemented.  `make objs` already builds all translation units.

TARGET  := Tripleslash
OBJDIR  := build
SRCS    := cpu6502.c a3mem.c a3io.c amiga_main.c
OBJS    := $(SRCS:%.c=$(OBJDIR)/%.o)
DEPS    := $(OBJS:.o=.d)

TOOLCHAIN ?= auto
DEBUG     ?= 0
A3_MANUAL_LIBS ?= 0
A3_NO_DOUBLE   ?= 0

# ---- toolchain selection ------------------------------------------------

# Prefer a compiler already in PATH, then the common /opt installs.
AMIGA_GCC := $(firstword \
    $(shell command -v m68k-amigaos-gcc 2>/dev/null) \
    $(wildcard /opt/amiga/bin/m68k-amigaos-gcc) \
    $(wildcard /opt/m68k-amigaos/bin/m68k-amigaos-gcc))

ifeq ($(TOOLCHAIN),auto)
  ifneq ($(AMIGA_GCC),)
    TOOLCHAIN := gcc
  else ifneq ($(shell command -v vc 2>/dev/null),)
    TOOLCHAIN := vbcc
  else
    TOOLCHAIN := none
  endif
endif

CPPFLAGS += -I.

ifeq ($(A3_MANUAL_LIBS),1)
  CPPFLAGS += -DA3_MANUAL_LIBS
endif
ifeq ($(A3_NO_DOUBLE),1)
  CPPFLAGS += -DA3_NO_DOUBLE
endif

ifeq ($(TOOLCHAIN),gcc)
  CC ?= $(AMIGA_GCC)
  ifeq ($(origin CC),default)
    CC := $(AMIGA_GCC)
  endif
  ifeq ($(strip $(CC)),)
    $(error m68k-amigaos-gcc not found: set CC or use TOOLCHAIN=vbcc)
  endif

  CFLAGS += -noixemul -std=gnu99 -Wall -Wextra
  # NDK tag lists store pointers in TagItem.ti_Data (32-bit on m68k).
  CFLAGS += -Wno-int-conversion
  ifeq ($(DEBUG),1)
    CFLAGS += -O0 -g
  else
    CFLAGS += -O2
  endif
  LDFLAGS  += -noixemul
  ifeq ($(A3_MANUAL_LIBS),0)
    LDLIBS += -lamiga
  endif
  DEPFLAGS := -MMD -MP

  COMPILE = $(CC) $(CPPFLAGS) $(CFLAGS) $(DEPFLAGS) -c $< -o $@
  LINK    = $(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

else ifeq ($(TOOLCHAIN),vbcc)
  VC ?= vc
  CC := $(VC)

  CFLAGS += +aos68k -c99 -O2
  ifeq ($(DEBUG),1)
    CFLAGS += -O0
  endif
  LDFLAGS += +aos68k
  ifeq ($(A3_MANUAL_LIBS),0)
    LDLIBS += -lauto
  endif

  COMPILE = $(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
  LINK    = $(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

else ifeq ($(TOOLCHAIN),none)
  COMPILE = @echo "error: no Amiga cross compiler found (install m68k-amigaos-gcc or vbcc, or set CC/VC)" >&2; exit 1
  LINK    = @echo "error: no Amiga cross compiler found (install m68k-amigaos-gcc or vbcc, or set CC/VC)" >&2; exit 1

else
  $(error unknown TOOLCHAIN '$(TOOLCHAIN)' (use gcc or vbcc))
endif

# ---- check: run PETSCII Robots ------------------------------------------

# Apple III SOS disk image from the sibling PETSCIIRobots-III repository.
PETSCII_DISK ?= ../PETSCIIRobots-III/PETROBOTS-140.po

# Amiga machine that executes $(TARGET).  Leave empty when building/running
# on an Amiga.  On a cross-development host, point it at an Amiga emulator:
#   make check EMU="vamos -m 8192"
#   make check EMU="fs-uae --amiga-model=A1200"
EMU ?=

# ---- rules --------------------------------------------------------------

.PHONY: all objs check clean distclean help

all: $(TARGET)

objs: $(OBJS)

check: $(TARGET)
	@test -f "$(PETSCII_DISK)" || { \
		echo "error: PETSCII Robots disk not found: $(PETSCII_DISK)" >&2; \
		echo "       override with PETSCII_DISK=/path/to/PETROBOTS-140.po" >&2; \
		exit 1; \
	}
	$(EMU) $(TARGET) "$(PETSCII_DISK)"

$(TARGET): $(OBJS)
	$(LINK)

$(OBJDIR)/%.o: %.c | $(OBJDIR)
	$(COMPILE)

$(OBJDIR):
	mkdir -p $@

clean:
	rm -rf $(OBJDIR) $(TARGET)

distclean: clean

help:
	@echo "Tripleslash build"
	@echo "  make [TOOLCHAIN=gcc|vbcc] [DEBUG=1] [A3_MANUAL_LIBS=1] [A3_NO_DOUBLE=1]"
	@echo "  make objs     compile only"
	@echo "  make check    run $(TARGET) with PETSCII Robots ($(PETSCII_DISK))"
	@echo "  make clean    remove $(OBJDIR)/ and $(TARGET)"

-include $(DEPS)
