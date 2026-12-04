"""Generate the same forward declarations as the Makefile, without shell pipes."""
from pathlib import Path
import sys

directory = Path(sys.argv[1])
lines = (directory / "opcodes_impl.c").read_text().splitlines()
(directory / "opcodes_decl.h").write_text("\n".join(line + ";" for line in lines if line.startswith("static void")) + "\n")
