# Retro68 (m68k-apple-macos GCC 16, the Multiversal Interfaces): classic
# 68k Mac applications (ADR-0028). RETRO68 is the toolchain folder.
RETRO68 ?= $(HOME)/opt/Retro68-build/toolchain
CROSS  ?= $(RETRO68)/bin/m68k-apple-macos-
CC     := $(CROSS)gcc
LD     := $(CROSS)gcc
AR     := $(CROSS)ar
STRIP  := true
REZ    := $(RETRO68)/bin/Rez
REZINC := $(RETRO68)/RIncludes

# The colour Mac first: 68020 and up, no FPU assumed. CPU68K=68000 for the
# black-and-white Macs (later).
CPU   := -m68020 -msoft-float
LDCPU := -m68020 -msoft-float
ifeq ($(CPU68K),68000)
  CPU   := -m68000
  LDCPU := -m68000
endif

WARN := -Wall -Wextra -Wno-unused-parameter -Wno-multichar
OPT  ?= -O2 -fomit-frame-pointer
STD  := -std=gnu99
DEFS := -DFRUA_MAC

CFLAGS  := $(CPU) $(STD) $(WARN) $(OPT) $(DEFS)
ASFLAGS := $(CPU) $(DEFS)
LDFLAGS := $(LDCPU)
LDLIBS  :=
