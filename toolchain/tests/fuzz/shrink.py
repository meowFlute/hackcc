#!/usr/bin/env python3
"""Find the bug in a program that fuzz.py kept.

  shrink.py [-O LEVEL] [-t SECONDS] DIR/sSEED

Prints the first value of the program's checksum that differs from the host's,
with the expression, then removes statements for as long as the result stays
wrong, and prints what is left. That may still contain parts that do not matter.
"""
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile
import time

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(HERE.parent))
from emulator import HACKEMU

HASH = re.compile(r"#define H\(x\) (.*)")


def run(command, seconds=20):
    try:
        return subprocess.run([str(c) for c in command], capture_output=True,
                              text=True, timeout=seconds)
    except subprocess.TimeoutExpired:
        return None


def trace(stem, level, work):
    """Record every step of the checksum on both sides."""
    host, target = work / "t.cc", work / "t.c"
    for path, source in ((host, stem.with_suffix(".cc")),
                         (target, stem.with_suffix(".c"))):
        log = ('printf("%d %s\\n",(int)h.v,#x);' if path is host
               else "trace[ntrace++]=h;")
        text = source.read_text().replace(
            "u16 h;", "int ntrace;\n" + ("" if path is host else
                                         "u16 trace[3000];\n") + "u16 h;", 1)
        path.write_text(HASH.sub(
            lambda m: f"#define H(x) do{{{m[1]};{log}}}while(0)", text, count=1))
    built = run(["g++", "-w", host, "-o", work / "host"])
    if built is None or built.returncode:
        return "cannot build the traced host program"
    values = [line.split(" ", 1) for line in
              run([work / "host"]).stdout.splitlines()[:-1]]
    built = run([ROOT / "scripts" / "hack-cc", "-w", f"-O{level}", target,
                 "-o", work / "t.elf"], 60)
    if built is None or built.returncode:
        return "with the trace the program is too large, or fails to compile"
    names = run([ROOT / "binutils" / "hack-nm", work / "t.elf"]).stdout
    at = int(re.search(r"^(\w+) \w trace$", names, re.M)[1], 16)
    dump = run([HACKEMU, "-n", 90000000, "-d", f"{at}:{at + len(values) - 1}",
                work / "t.elf"], 60)
    got = [int(x, 16) for x in re.findall(r"0x([0-9A-F]{4})\b", dump.stdout)]
    for i, ((want, expression), value) in enumerate(zip(values, got)):
        if int(want) != value:
            return f"value {i} of {len(values)} differs: {expression}"
    return "no value differs"


def is_bad(head, host_head, body, level, work):
    """Is it valid C, and does it still give another result?"""
    (work / "a.cc").write_text("\n".join(host_head + body))
    (work / "a.c").write_text("\n".join(head + body))
    results = set()
    for init in ("zero", "pattern"):        # finds uninitialized variables
        built = run(["g++", "-w", "-O0", f"-ftrivial-auto-var-init={init}",
                     "-fsanitize=undefined", "-fno-sanitize-recover",
                     work / "a.cc", "-o", work / "a"])
        if built is None or built.returncode:
            return False
        result = run([work / "a"], 2)
        if result is None or result.returncode or not result.stdout:
            return False
        results.add(result.stdout)
    if len(results) != 1:
        return False
    built = run([ROOT / "scripts" / "hack-cc", "-w", f"-O{level}", work / "a.c",
                 "-o", work / "a.hack"])
    if built is None or built.returncode:
        return built is not None and "compiler error" in built.stderr
    result = run([HACKEMU, "-n", 20000000, "-d", "R13", work / "a.hack"])
    if result is None:
        return False
    found = re.search(r"RAM\[\s*13\]\s*=\s*(-?\d+)", result.stdout)
    return (not found or result.returncode != 0 or
            int(found[1]) & 0xffff != int(results.pop()) & 0xffff)


def split(lines):
    """One statement a line, but the macros of the checksum stay as they are."""
    result = []
    for line in lines:
        if line.startswith(("#", "void HD(")) or "return h;" in line:
            result.append(line)
        else:
            result += [part for part in
                       re.sub(r"([;{}])", r"\1\n", line).split("\n")
                       if part.strip()]
    return result


def shrink(bad, body, end):
    pieces = split(body)
    if bad(pieces):
        body = pieces
    i = 0
    while i < len(body) and time.monotonic() < end:     # whole blocks
        if "{" in body[i] and "main" not in body[i]:
            depth, j = 0, i
            while j < len(body):
                depth += body[j].count("{") - body[j].count("}")
                j += 1
                if depth == 0:
                    break
            for first, last in ((i, j), (max(i - 1, 0), j)):
                shorter = body[:first] + body[last:]
                if bad(shorter):
                    body = shorter
                    break
            else:
                i += 1
            continue
        i += 1
    size = 8
    while time.monotonic() < end:
        i, removed = 0, False
        while i < len(body) and time.monotonic() < end:
            shorter = body[:i] + body[i + size:]
            if not any("return h;" in line for line in body[i:i + size]) \
                    and bad(shorter):
                body, removed = shorter, True
            else:
                i += size
        if size == 1 and not removed:
            break
        size = max(1, size // 2)
    return body


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("-O", dest="level", default="1")
    parser.add_argument("-t", type=float, default=60, metavar="SECONDS")
    parser.add_argument("stem", type=pathlib.Path)
    args = parser.parse_args()
    lines = args.stem.with_suffix(".c").read_text().split("\n")
    host_head = args.stem.with_suffix(".cc").read_text().split("\n")[:2]
    head, body = lines[:3], lines[3:]
    with tempfile.TemporaryDirectory() as scratch:
        work = pathlib.Path(scratch)

        def bad(text):
            return is_bad(head, host_head, text, args.level, work)

        if not bad(body):
            sys.exit(f"the result at -O{args.level} is right")
        print(trace(args.stem, args.level, work), flush=True)
        body = shrink(bad, body, time.monotonic() + args.t)
    print("\n".join(line for line in head + body if line.strip()))


if __name__ == "__main__":
    main()
