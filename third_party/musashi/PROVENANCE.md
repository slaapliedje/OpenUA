# Musashi — vendored 68k CPU core

- Upstream: <https://github.com/kstenerud/Musashi>
- Commit: `313ebf1bd9f4d0d93341eb5ce21fd8a119e9dbdd` (2026-03-08)
- Licence: MIT (Karl Stenerud; see the header of `m68kcpu.c` and
  `readme.txt`). `softfloat/` is John R. Hauser's SoftFloat 2b as
  repackaged by MAME (its own permissive licence, in `softfloat/README.txt`
  and the source headers).
- Used by: `host/uavm` (ADR-0027), the modern-host runner. Not part of
  any 68k build.

Copied as released, minus `test/`, `example/` and the upstream Makefile.
`m68kops.c`/`m68kops.h` are generated at build time by `m68kmake`
(host/Makefile writes them to `host/build/`). OpenUA's configuration
(the trap callback, no 68040) is passed on the compiler command line in
`host/Makefile`; no file here is edited. Update by copying a newer
release over these files and recording the commit above.
