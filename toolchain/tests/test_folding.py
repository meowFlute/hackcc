#!/usr/bin/env python3
"""Compare the compiler's floating constant expressions with the host's."""
import random
import re
import subprocess
import tempfile
import unittest
from pathlib import Path

COMPILER = Path(__file__).resolve().parents[2] / "compiler" / "hack-ccom"
COUNT = 400


def constant(r, kind):
    if r.random() < .15:
        name = 'float' if kind == 'f' else 'double'
        return f"({name}){r.randint(1, 2**31 - 1) >> r.randint(0, 30)}"
    text = r.choice(["0.0", "1.0", "0.5", "3.0", "65536.0", "0.1"])
    choice = r.random()
    if choice > .15:
        low, high = (-6, 9) if choice > .35 else (
            (-44, 37) if kind == "f" else (-322, 306))
        text = repr(r.uniform(1, 10) * 10.0 ** r.randint(low, high))
    return r.choice(["", "", "-"]) + text + ("F" if kind == "f" else "")


def expression(r):
    kind = r.choice("fd")
    a, b = constant(r, kind), constant(r, r.choice([kind] * 4 + ["f", "d"]))
    if b.lstrip("-").startswith("0.0") or b.endswith(")0"):
        b = "2.0"
    operator = r.choice(["+", "-", "*", "/"] * 3 + ["<", "==", ">=", "!="])
    text = f"({a}){operator}({b})"
    if r.random() < .2:
        text = f"(float)({text})"
    if r.random() < .2:
        text = f"({text}){r.choice('+-*')}({constant(r, kind)})"
    return r.choice(["float", "double"]), text


def is_nan(words):
    infinity = 0x7ff0 if len(words) == 4 else 0x7f80
    return (words[-1] & infinity == infinity and
            any([words[-1] & ~infinity & 0x7fff, *words[:-1]]))


class FoldingTests(unittest.TestCase):
    def compare(self, seed):
        r = random.Random(seed)
        cases = [expression(r) for _ in range(COUNT)]
        data = "".join(f"{kind} v{i} = {text};\n"
                       for i, (kind, text) in enumerate(cases))
        host = "#include <stdio.h>\n#include <string.h>\n" + data + (
            "int main(void) { unsigned short w[4]; unsigned k;\n" + "".join(
                f"memcpy(w, &v{i}, sizeof v{i}); for (k = 0; k < sizeof v{i}"
                " / 2; k++) printf(\"%u \", w[k]); puts(\"\");\n"
                for i in range(COUNT)) + "return 0; }\n")
        with tempfile.TemporaryDirectory() as work:
            program = Path(work) / "host"
            subprocess.run(["gcc", "-w", "-O0", "-ffp-contract=off", "-x", "c",
                            "-", "-o", str(program)], input=host, text=True,
                           check=True)
            output = subprocess.run([str(program)], capture_output=True,
                                    text=True, check=True).stdout
        assembly = subprocess.run([str(COMPILER), "-std=gnu89", "-"],
                                  input=data, capture_output=True, text=True,
                                  check=True).stdout
        found = {(int(v), int(at)): int(value) for v, at, value in
                 re.findall(r"^\.init v(\d+) (\d+) (\d+)$", assembly, re.M)}
        for i, line in enumerate(output.splitlines()):
            want = [int(word) for word in line.split()]
            got = [found.get((i, k), 0) for k in range(len(want))]
            if not (is_nan(want) and is_nan(got)):
                self.assertEqual(got, want, cases[i])

    def test_constants(self):
        for seed in range(3):
            with self.subTest(seed=seed):
                self.compare(seed)


if __name__ == "__main__":
    unittest.main()
