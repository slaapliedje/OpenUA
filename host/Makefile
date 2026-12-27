# uavm — the modern-host runner (ADR-0027). A native build: the host's own
# C compiler and SDL2. Runs the 68k guest openua.vm (make MACHINE=vm).
#
#   make -C host            -> host/uavm
#   host/uavm -C data/work/gamedata openua.vm
#
# Musashi (third_party/musashi, MIT) generates its opcode tables with its
# own m68kmake; that runs here, into build/.

#   make -C host WIN64=1    -> host/uavm.exe (MinGW-w64 cross build; put
#                             SDL2.dll beside it). SDL2_MINGW names the SDL2
#                             MinGW development folder.

HOSTCC  ?= cc                 # m68kmake runs at build time, on this machine
MUSASHI := ../third_party/musashi

#   make -C host DOS=1      -> host/UAVM.EXE (Open Watcom, 32-bit DOS under
#                             DOS/32A, ADR-0029; WATCOM names the toolchain)

ifeq ($(DOS),1)
WATCOM     ?= $(HOME)/dev/toolchains/watcom
export WATCOM
export INCLUDE := $(WATCOM)/h
export PATH    := $(WATCOM)/binl64:$(PATH)
CC         := owcc
SDL_CFLAGS :=
SDL_LIBS   :=
B          := build-dos
EXE        := UAVM.EXE
CFLAGS     := -bdos32a -O2 -std=c99 -fno-stack-check -mstack-size=262144
else ifeq ($(WIN64),1)
CC         := x86_64-w64-mingw32-gcc
SDL2_MINGW ?= $(HOME)/dev/toolchains/sdl2-mingw/SDL2-2.32.10/x86_64-w64-mingw32
SDL_CFLAGS := -I$(SDL2_MINGW)/include/SDL2 -Dmain=SDL_main
SDL_LIBS   := -L$(SDL2_MINGW)/lib -lmingw32 -lSDL2main -lSDL2 -mwindows \
              -lwinmm -static-libgcc
B          := build-win64
EXE        := uavm.exe
else
CC      ?= cc
SDL_CFLAGS ?= $(shell pkg-config --cflags sdl2)
SDL_LIBS   ?= $(shell pkg-config --libs sdl2)
B       := build
EXE     := uavm
endif

# The trap callback (uavm_trap) is how GEMDOS, BIOS, XBIOS and the VM's own
# calls are done: before the CPU takes the exception.
MUSASHI_DEFS := -DM68K_TRAP_HAS_CALLBACK=M68K_OPT_SPECIFY_HANDLER \
                '-DM68K_TRAP_CALLBACK(t)=uavm_trap(t)' \
                -DM68K_EMULATE_040=M68K_OPT_OFF \
                -DM68K_SAVE_DA_FOR_BUS_ERROR=0

CFLAGS  ?= -O2 -g
ifeq ($(DOS),1)
CFLAGS  += -I$(MUSASHI) -I$(B) -I. -Wc,-fi=uavm_dos.h
else
CFLAGS  += -Wall -I$(MUSASHI) -I$(B) $(MUSASHI_DEFS) -include uavm_cb.h
endif
ifeq ($(DOS),1)
HOSTOBJ := $(B)/video_dos.o $(B)/audio_dos.o
else
HOSTOBJ := $(B)/video.o $(B)/audio.o
endif
# AdLib music: adlconvert's AIL Ad Lib driver, and off DOS its Nuked OPL3
ADL    := ../third_party/adlconvert
ADLOBJ := $(B)/adl_gtl.o $(B)/adl_xmidi.o $(B)/adl_ailopl.o $(B)/adl_stream.o
ifneq ($(DOS),1)
ADLOBJ += $(B)/adl_opl3.o
endif
OBJ := $(B)/uavm.o $(B)/gemdos.o $(B)/midi.o $(B)/opl.o $(ADLOBJ) $(HOSTOBJ) \
       $(B)/m68kcpu.o $(B)/m68kops.o $(B)/m68kdasm.o $(B)/softfloat.o

$(EXE): $(OBJ)
	$(CC) $(if $(filter 1,$(DOS)),-bdos32a -mstack-size=262144,) -o $@ $(OBJ) $(SDL_LIBS) $(if $(filter 1,$(DOS)),,-lm)

$(B):
	mkdir -p $(B)

$(B)/m68kmake: $(MUSASHI)/m68kmake.c | $(B)
	$(HOSTCC) -O1 -o $@ $<

$(B)/m68kops.c $(B)/m68kops.h: $(B)/m68kmake $(MUSASHI)/m68k_in.c
	$(B)/m68kmake $(B) $(MUSASHI)/m68k_in.c > /dev/null

$(B)/m68kcpu.o: $(MUSASHI)/m68kcpu.c $(B)/m68kops.h $(MUSASHI)/m68kfpu.c $(MUSASHI)/m68kmmu.h
	$(CC) $(CFLAGS) -w -c -o $@ $<
$(B)/m68kops.o: $(B)/m68kops.c
	$(CC) $(CFLAGS) -w -c -o $@ $<
$(B)/m68kdasm.o: $(MUSASHI)/m68kdasm.c
	$(CC) $(CFLAGS) -w -c -o $@ $<
$(B)/softfloat.o: $(MUSASHI)/softfloat/softfloat.c
	$(CC) $(CFLAGS) -w -c -o $@ $<

$(B)/adl_opl3.o: $(ADL)/third_party/nuked-opl3/opl3.c | $(B)
	$(CC) $(CFLAGS) -w -c -o $@ $<
$(B)/adl_%.o: $(ADL)/src/%.c | $(B)
	$(CC) $(CFLAGS) -w -c -o $@ $<
$(B)/opl.o: opl.c uavm.h $(B)/m68kops.h
	$(CC) $(CFLAGS) -I$(ADL)/src -I$(ADL)/third_party/nuked-opl3 -c -o $@ $<

$(B)/%.o: %.c uavm.h $(B)/m68kops.h
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -c -o $@ $<

clean:
	rm -rf build build-win64 build-dos uavm uavm.exe UAVM.EXE

.PHONY: clean
