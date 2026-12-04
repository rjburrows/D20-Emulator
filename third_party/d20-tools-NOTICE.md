# D-20 Tools reference and text tables

The native format/event work and descriptive name tables were reviewed against
`rjburrows/roland-d20-tools`, commit
`6407d918cac3b883acca0d6f6e707d6d7a810407` (2026-11-14 review).

https://github.com/rjburrows/roland-d20-tools

Its Python program is not bundled or required at runtime. The native C++ port
uses it as a research reference and test comparison, with the original ROMs
and instruction behavior authoritative. The descriptive preset/PCM name tables
in `src/d20_tools_names.h` were transcribed from its MIT-licensed reports module.
D-110 conversion behavior was additionally reviewed against the local tools
repository at `af4478ff4a5fa08e544a63577f1a39084004211d`. The C++ exporter
uses the existing immutable document/report model and bounded native worker;
it does not bundle or execute the Python converter. SysEx output was compared
byte-for-byte with that converter on a controlled fixture. Hardware firmware
validation and its limits are recorded in `docs/d110-export.md`.
No ROM bytes, factory PCM audio or user backup files are included.

MIT License

Copyright (c) 2026 Roland D-20 Tools contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
