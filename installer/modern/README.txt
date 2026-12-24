OpenUA for Linux, Windows and macOS
===================================

OpenUA is an open engine for SSI's Unlimited Adventures (FRUA, 1993), and it
also plays the Gold Box games FRUA never could (Champions of Krynn, Death
Knights of Krynn, The Dark Queen of Krynn). This is its build for modern
computers: the same engine the Atari and Amiga run, inside a small 68k
machine of its own (uavm, ADR-0027 in the source), so a fix made on one
machine plays the same on every one.

The zip holds:

  uavm (uavm.exe)   the program you start
  SDL2.dll          (Windows only) the display, sound and input library
  openua.vm         the engine itself
  stage_dos.py ...  the tools that make a game folder from your own FRUA
  README.md, GAMEDATA.md and the licences

The game data is NOT in the zip: it is SSI's, and you need your own copy of
Unlimited Adventures (the GOG or Steam DOS release works).


Making the game folder (once)
-----------------------------

With Python 3 installed, from the unzipped folder:

    python3 stage_dos.py "C:/GOG Games/Forgotten Realms UA" OPENUA

(on Linux or macOS give the path of your FRUA install). That builds a
complete game folder called OPENUA. GAMEDATA.md has the details and the
other routes.

Then copy uavm (uavm.exe and SDL2.dll on Windows) and openua.vm into
OPENUA. Starting uavm with no arguments plays the folder it is in.


Playing
-------

  Windows   double-click uavm.exe in the game folder
  Linux     ./uavm in the game folder (needs SDL2: libsdl2-2.0-0 on
            Debian/Ubuntu/Mint, sdl2 on Arch/Fedora)
  macOS     no ready-made program yet: `brew install sdl2 pkg-config`, then
            `make -C host` in a clone of the source makes host/uavm

Or from anywhere:  uavm -C /path/to/game/folder /path/to/openua.vm

The window picks the largest size up to 4x that fits your screen. F12 saves
a screenshot as uavm-shot.ppm in the game folder. Quit from the game's own
menu.

Settings for testing (environment variables): UAVM_NOSOUND=1 runs silent,
UAVM_LOG=1 prints the engine's log, UAVM_FTRACE=1 names every file the
engine opens.


Licences
--------

OpenUA is GPL-2.0 (LICENSE). The 68k CPU core is Musashi (MIT, see
MUSASHI.txt). SDL2 is zlib-licensed (SDL2-LICENSE.txt, Windows only).
Source: https://github.com/slaapliedje/OpenUA
