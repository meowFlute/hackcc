"""hack-cc and hackasm with a Python of their own, for Windows and macOS: one program,
whose name says which of the two it is. build.sh makes hack_cc.py from scripts/hack-cc."""
import sys
from pathlib import Path

import hack_cc
import hackasm

if __name__ == "__main__":
    # A console of Windows may have an encoding that lacks a character.
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(errors="replace")
    name = Path(sys.executable).stem
    sys.exit(hackasm.main() if name == "hackasm" else hack_cc.run())
