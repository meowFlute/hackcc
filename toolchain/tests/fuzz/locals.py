#!/usr/bin/env python3
"""Check the variables hackdbg shows in optimized code.

Compiles random programs at -O0, where every variable has a home, and at -O1
and -O2. Whenever an optimized program reaches a source line, every value the
debugger would show is compared with the unoptimized program in the same call of
the function. If both reach the line equally often, the values of each visit must
agree. Otherwise code of the line was moved, and the value must be one that the
variable had at some time. "Optimized out" is always allowed, and counted.
The values must be the same if the debug information comes from an ELF file.
Arrays and variables whose address is taken are shown as they are in memory; the
optimizer may have moved or removed an assignment there, which is only counted.

  locals.py [-t SECONDS] [-s FIRST_SEED] [-j JOBS] [--keep DIR]
"""
import argparse
import collections
import concurrent.futures as cf
import pathlib
import random
import re
import subprocess
import sys
import tempfile
import time

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(HERE.parent))
import emulator

OBJCOPY = ROOT / "binutils" / "hack-objcopy"
TYPES = ["int"] * 5 + ["unsigned", "long", "char", "unsigned long", "float", "double"]


class Program:
    def __init__(self, seed):
        self.r = random.Random(seed)
        self.lines, self.scopes, self.count = [], [], 0
        self.depth = self.loops = 0
        self.functions = []

    def add(self, text):
        self.lines.append("\t" * self.depth + text)

    def names(self, kind="scalar", writable=False):
        return [n for scope in self.scopes for n, k, w in scope
                if k == kind and (w or not writable)]

    def atom(self):
        r = self.r
        names = self.names()
        if names and r.random() < .75:
            return r.choice(names)
        if self.names("array") and r.random() < .3:
            return f"{r.choice(self.names('array'))}[{r.randrange(4)}]"
        return r.choice(["g1", "g2", str(r.randrange(-9, 40))])

    def expr(self, depth=2):
        r = self.r
        if not depth or r.random() < .3:
            return self.atom()
        if r.random() < .1:
            return f"({self.expr(1)} / {r.choice([2, 3, 7])})"
        return f"({self.expr(depth - 1)} {r.choice(['+', '-', '+', '-', '*'])} {self.expr(depth - 1)})"

    def cond(self):
        return f"{self.expr(1)} {self.r.choice(['<', '>', '==', '!=', '<=', '>='])} {self.expr(1)}"

    def new(self, prefix="v"):
        self.count += 1
        return f"{prefix}{self.count}"

    def block(self, n, declare=True):
        self.depth += 1
        self.scopes.append([])
        if declare:
            for _ in range(self.r.randrange(0, 4)):
                self.declare()
            if self.r.random() < .2:
                name = self.new("a")
                self.add(f"int {name}[4] = {{{self.r.randrange(9)}, 2, 3, 4}};")
                self.scopes[-1].append((name, "array", True))
        for _ in range(n):
            self.statement()
        self.scopes.pop()
        self.depth -= 1

    def declare(self):
        name = self.new()
        init = self.expr(1) if self.r.random() < .5 else str(self.r.randrange(50))
        # now and then hide an outer variable
        outer = self.names(writable=True)
        if len(self.scopes) > 1 and outer and self.r.random() < .15:
            hidden = self.r.choice(outer)
            if not any(hidden == n for n, _, _ in self.scopes[-1]):
                name, init = hidden, str(self.r.randrange(50))
        self.add(f"{self.r.choice(TYPES)} {name} = {init};")
        self.scopes[-1].append((name, "scalar", True))

    def statement(self):
        r = self.r
        writable = self.names(writable=True)
        k = r.random()
        if k < .08 and self.functions:
            # alone in its statement: the order of calls is unspecified
            name, n = r.choice(self.functions)
            self.add(f"{r.choice(writable + ['g1'])} = "
                     f"{name}({', '.join(self.atom() for _ in range(n))});")
        elif k < .42 and writable:
            v = r.choice(writable)
            self.add(r.choice([f"{v} = {self.expr()};", f"{v} = {self.expr()};",
                               f"{v} = {r.randrange(100)};", f"{v} = {self.atom()};",
                               f"{v} += {self.expr(1)};", f"{v}++;", f"{v} -= {self.atom()};"]))
        elif k < .5:
            self.add(f"{r.choice(['g1', 'g2'])} = {self.expr()};")
        elif k < .55 and self.names("array"):
            self.add(f"{r.choice(self.names('array'))}[{r.randrange(4)}] = {self.expr(1)};")
        elif k < .6 and writable:
            self.add(f"set(&g1, {r.choice(writable)});")
        elif k < .63 and self.names("pointed"):
            self.add(f"set(&{r.choice(self.names('pointed'))}, {self.atom()});")
        elif k < .78 and self.depth < 5:
            self.add(f"if ({self.cond()}) {{")
            self.block(r.randrange(1, 4))
            if r.random() < .5:
                self.add("} else {")
                self.block(r.randrange(1, 3))
            self.add("}")
        elif k < .95 and self.depth < 5 and self.loops < 2:
            self.loop()
        elif self.loops and self.depth > 2:
            self.add(f"if ({self.cond()})")
            self.add(f"\t{r.choice(['break', 'continue'])};")
        else:
            self.add(f"g2 += {self.atom()};")

    def loop(self):
        r = self.r
        i = self.new("i")
        n = r.choice([1, 2, 3, 4, 5, 8])
        self.add("{")
        self.depth += 1
        self.add(f"int {i};")
        self.scopes.append([(i, "scalar", False)])
        kind = r.random()
        self.loops += 1
        if kind < .5:
            self.add(f"for ({i} = 0; {i} < {n}; {i}++) {{")
            self.block(r.randrange(1, 5))
            self.add("}")
        elif kind < .7:
            self.add(f"for ({i} = {n * 2}; {i} > 0; {i} -= 2) {{")
            self.block(r.randrange(1, 4))
            self.add("}")
        else:
            self.add(f"{i} = {n};")
            self.add(f"while ({i}-- > 0) {{")
            self.block(r.randrange(1, 4))
            self.add("}")
        self.loops -= 1
        if r.random() < .5:
            self.add(f"g1 += {i};")
        self.scopes.pop()
        self.depth -= 1
        self.add("}")

    def function(self, name, nparams):
        types = [self.r.choice(TYPES) for _ in range(nparams)]
        params = [self.new("p") for _ in types]
        text = ", ".join(f"{t} {p}" for t, p in zip(types, params)) or "void"
        self.add(f"int {name}({text})")
        self.add("{")
        self.depth += 1
        self.scopes = [[(p, "scalar", True) for p in params]]
        if self.r.random() < .3:
            pointed = self.new("t")
            self.add(f"int {pointed} = 5;")
            self.scopes[0].append((pointed, "pointed", False))
            self.scopes[0].append((pointed, "scalar", False))
        for _ in range(self.r.randrange(1, 5)):
            self.declare()
        for _ in range(self.r.randrange(3, 9)):
            self.statement()
        self.add(f"return {self.expr(1)};")
        self.depth -= 1
        self.add("}")
        if name != "main":
            self.functions.append((name, nparams))

    def text(self):
        self.lines = ["int g1 = 3, g2 = 5;", "void set(int *p, int x)", "{",
                      "\t*p = x;", "}"]
        for i in range(self.r.randrange(1, 4)):
            self.function(f"f{i}", self.r.randrange(0, 4))
        self.function("main", 0)
        return "\n".join(self.lines) + "\n"


def parse(output):
    """{(activation, line): [{variable: value} per visit]}, functions"""
    visits, calls, ended = collections.defaultdict(list), [], False
    for text in output.splitlines():
        words = text.split(" ")
        if words[0] == "C":
            calls.append(words[2])
        elif words[0] == "L":
            visits[int(words[1]), int(words[2])].append(
                dict(w.split("=", 1) for w in words[3:]))
        elif words[0] == "END":
            ended = words[1] == "1"
        else:
            raise ValueError(text)
    return visits, calls, ended


def compare(truth, seen, stats, arrays, loose=False):
    """arrays: {name: line of its declaration}; before that it has any contents.
    loose: a call may return to where the next line's assignment has been made,
    as the arguments are gone by then (-Os)."""
    ever = collections.defaultdict(set)
    for (call, _), visits in truth.items():
        for values in visits:
            for name, value in values.items():
                ever[call, name].add(value)
    for key, visits in seen.items():
        real = truth.get(key)
        if real is None:
            stats["lines unknown"] += 1
            continue
        for i, values in enumerate(visits):
            for name, value in values.items():
                if key[1] <= arrays.get(name.split("#")[0], 0):
                    continue
                if value[0] == "?":
                    stats["unset" if value == "?u" else "optimized out"] += 1
                    # "} else {" is one line for both branches
                    if value == "?u" and len(real) == len(visits) and all(
                            v.get(name, "?u")[0] != "?" for v in real):
                        return f"line {key[1]}: {name} is said to be unset"
                    continue
                if len(real) == len(visits) and not loose:
                    allowed = [real[i].get(name)]
                else:
                    allowed = list(ever[key[0], name])
                # -O0 has no value where nothing was assigned
                if value not in allowed and name[0] in "at":
                    stats["memory differs"] += 1
                    continue
                if value not in allowed and "?u" not in allowed:
                    return (f"line {key[1]}, call {key[0]}, visit {i}: "
                            f"{name} = {value}, not {allowed[:6]}")
                stats["right"] += 1
    return None


def check(seed, work, dbgvars):
    source = work / f"l{seed}.c"
    source.write_text(Program(seed).text())
    stats = collections.Counter()
    truth = calls = None
    arrays = {}
    for number, line in enumerate(source.read_text().splitlines(), 1):
        found = re.match(r"\s*int (a\d+|t\d+)\b", line)
        if found:
            arrays[found.group(1)] = number
    for level in (0, 1, 2, "s"):
        rom = work / f"l{seed}_{level}.hack"
        built = subprocess.run([ROOT / "scripts" / "hack-cc", "-w", f"-O{level}", source,
                                "-o", rom], capture_output=True, text=True)
        if built.returncode:
            return seed, "compile: " + built.stderr[-300:], stats
        run = subprocess.run([dbgvars, rom], capture_output=True, text=True)
        if run.returncode:
            return seed, f"-O{level}: {(run.stdout + run.stderr)[-200:]}", stats
        elf = rom.with_suffix(".elf")
        subprocess.run([OBJCOPY, rom, elf], check=True)
        copy = subprocess.run([dbgvars, elf], capture_output=True, text=True)
        if plain(copy.stdout) != plain(run.stdout):
            return seed, f"-O{level}: the ELF file gives other values", stats
        visits, called, ended = parse(run.stdout)
        if not ended:
            stats["too long"] += 1
            return seed, None, stats
        if level == 0:
            truth, calls = visits, called
        elif called != calls:
            return seed, f"-O{level}: other calls", stats
        else:
            error = compare(truth, visits, stats, arrays, level == "s")
            if error:
                return seed, f"-O{level}: {error}", stats
    for path in work.glob(f"l{seed}*"):
        path.unlink()
    return seed, None, stats


def plain(output):
    """The output without the numbers of variables, which ELF does not keep, and
    without parameters after their scope: ELF has them as optimized out."""
    return [sorted(re.sub(r"#\d+", "", word) for word in line.split(" ")
                   if not word.endswith("=?o")) for line in output.splitlines()]


def build(work):
    subprocess.run(["make", "-s", "-C", OBJCOPY.parent], check=True)
    dbgvars = work / "dbgvars"
    sources = [emulator.DIRECTORY / name for name in
               ("hack.c", "hackmap.c", "hackvar.c", "hackelf.c")]
    subprocess.run(["gcc", "-O2", "-I", emulator.DIRECTORY,
                    HERE.parent / "dbgvars.c", *sources,
                    "-lm", "-o", dbgvars], check=True)
    return dbgvars


def run(seconds, seed, jobs, work):
    dbgvars = build(work)
    end = time.monotonic() + seconds
    stats, failures, seeds = collections.Counter(), [], iter(range(seed, seed + 10**6))
    with cf.ThreadPoolExecutor(jobs) as pool:
        running = {pool.submit(check, next(seeds), work, dbgvars) for _ in range(jobs)}
        while running:
            done, running = cf.wait(running, return_when=cf.FIRST_COMPLETED)
            for future in done:
                number, error, counts = future.result()
                stats += counts
                stats["programs"] += 1
                if error:
                    failures.append((number, error))
                if time.monotonic() < end:
                    running.add(pool.submit(check, next(seeds), work, dbgvars))
    return stats, failures


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("-t", type=float, default=30, metavar="SECONDS")
    parser.add_argument("-s", type=int, default=1, metavar="FIRST_SEED")
    parser.add_argument("-j", type=int, default=2, metavar="JOBS")
    parser.add_argument("--keep", metavar="DIR")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as scratch:
        work = pathlib.Path(args.keep or scratch)
        work.mkdir(parents=True, exist_ok=True)
        stats, failures = run(args.t, args.s, args.j, work)
    for number, error in sorted(failures):
        print(f"seed {number}: {error}")
    print(dict(stats), f"{len(failures)} bad")
    return bool(failures)


if __name__ == "__main__":
    sys.exit(main())
