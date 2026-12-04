# EmulatorKit libz180

Imported from [EtchedPixels/EmulatorKit](https://github.com/EtchedPixels/EmulatorKit/tree/b145b9003d94af73f92cca7f73c0ab1c6be6951d/libz180)
at commit `b145b9003d94af73f92cca7f73c0ab1c6be6951d`. The library headers
credit Gabriel Gambetta and specify GNU GPL version 2 or later. This
repository uses that code under GPL version 3. See [COPYING](COPYING).

The local changes to `z180.h` use `void*` callback user data in place of
integer handles so every emulated machine can supply its own bus context.
The CPU implementation and opcode specifications retain upstream bytes. The
opcode generator uses the C++ standard library for POSIX extended expressions
on MSVC, where the POSIX C header is unavailable.
The Makefile generates the opcode tables under the build directory.

The upstream generator declares SLP but its body is a no-op. The reset
probe explicitly fails if it reaches SLP or an illegal opcode. Full
instruction and timing coverage must be validated for the D-20 firmware
paths used by the release.
