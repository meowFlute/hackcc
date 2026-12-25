"""Where the emulator is that runs the compiled programs.

It is not in this repository. HACK_EMULATOR names its directory, which has the
program hackemu and its sources, hack.c and hack.h."""
import os
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def find():
    if "HACK_EMULATOR" in os.environ:
        return Path(os.environ["HACK_EMULATOR"]).resolve()
    for place in ("hackemu/emulator",):
        if (ROOT.parent / place / "hack.c").is_file():
            return ROOT.parent / place
    raise SystemExit("set HACK_EMULATOR to the directory of hackemu")


DIRECTORY = find()
HACKEMU = DIRECTORY / "hackemu"
LIBRARY = ROOT / "binutils" / "lib"


def build():
    subprocess.run(["make", "-s", "-C", str(DIRECTORY), "hackemu"], check=True,
                   capture_output=True, text=True)
