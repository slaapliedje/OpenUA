# uavm — the modern-host runner (ADR-0027). A native build: the host's own
# C compiler and SDL2. Runs the 68k guest openua.vm (make MACHINE=vm).
#
#   make -C host            -> host/uavm
#   host/uavm -C data/work/gamedata openua.vm
#
# Musashi (third_party/musashi, MIT) generates its opcode tables with its
# own m68kmake; that runs here, into build/.

CC      ?= cc
SDL_CFLAGS ?= $(shell pkg-config --cflags sdl2)
SDL_LIBS   ?= $(shell pkg-config --libs sdl2)
MUSASHI := ../third_party/musashi
B       := build

# The trap callback (uavm_trap) is how GEMDOS, BIOS, XBIOS and the VM's own
# calls are done: before the CPU takes the exception.
MUSASHI_DEFS := -DM68K_TRAP_HAS_CALLBACK=M68K_OPT_SPECIFY_HANDLER \
                '-DM68K_TRAP_CALLBACK(t)=uavm_trap(t)' \
                -DM68K_EMULATE_040=M68K_OPT_OFF

CFLAGS  ?= -O2 -g
CFLAGS  += -Wall -I$(MUSASHI) -I$(B) $(MUSASHI_DEFS) -include uavm_cb.h
OBJ := $(B)/uavm.o $(B)/gemdos.o $(B)/video.o $(B)/audio.o \
       $(B)/m68kcpu.o $(B)/m68kops.o $(B)/m68kdasm.o $(B)/softfloat.o

uavm: $(OBJ)
	$(CC) -o $@ $(OBJ) $(SDL_LIBS) -lm

$(B):
	mkdir -p $(B)

$(B)/m68kmake: $(MUSASHI)/m68kmake.c | $(B)
	$(CC) -O1 -o $@ $<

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

$(B)/%.o: %.c uavm.h $(B)/m68kops.h
	$(CC) $(CFLAGS) $(SDL_CFLAGS) -c -o $@ $<

clean:
	rm -rf $(B) uavm

.PHONY: clean
