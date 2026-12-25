"""programs.py DIR: write some of the fuzzer's programs, for check.sh. They compute with
every type, so a compiler that depends on its host's long or long double differs."""
import os
import shutil
import sys
from pathlib import Path

FUZZ = Path(__file__).resolve().parents[1] / "toolchain" / "tests" / "fuzz"
os.environ.setdefault("HACK_EMULATOR", ".")     # not used
sys.dont_write_bytecode = True
sys.path.insert(0, str(FUZZ))
import fuzz  # noqa: E402

out = Path(sys.argv[1])
shutil.copy(FUZZ / "target.h", out)
for seed in range(1, 13):
    text = ("#define WIDE\n" * (seed % 2 == 0) + "#define T16 int\n#define TU16 unsigned int\n"
            '#include "target.h"\n' + fuzz.G(seed, seed % 2 == 0).prog())
    (out / f"fuzz{seed}.c").write_bytes(text.encode())
