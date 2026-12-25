#!/usr/bin/env python3
"""Tests of ELF files, Intel HEX and the hack-* tools."""
import random
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BIN = ROOT / "binutils"
HACK_CC = ROOT / "scripts" / "hack-cc"
HACKASM = ROOT / "scripts" / "hackasm.py"
sys.path.insert(0, str(ROOT / "toolchain" / "tests"))
import emulator
from emulator import HACKEMU

SOURCE = """\
struct pair { int first; struct pair *next; unsigned lo : 3, hi : 5; };
struct pair head;
static long total = 100000;
static int twice(int x)
{
\tint result = x + x;
\treturn result;
}
int main(void)
{
\tstruct pair p;
\tp.first = 4;
\thead.next = &p;
\ttotal += twice(p.first);
\treturn (int)total;
}
"""


def run(*args, check=True):
    result = subprocess.run([str(a) for a in args], capture_output=True, text=True)
    if check and result.returncode:
        raise AssertionError(f"{args}: {result.stderr}")
    return result


def tool(name, *args, **kwargs):
    return run(BIN / f"hack-{name}", *args, **kwargs).stdout


class BinutilsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        run("make", "-s", "-C", BIN)
        emulator.build()
        scratch = tempfile.TemporaryDirectory()
        cls.addClassCleanup(scratch.cleanup)
        cls.work = Path(scratch.name)
        cls.source = cls.work / "pair.c"
        cls.source.write_text(SOURCE)
        cls.elf = cls.work / "pair.elf"
        cls.rom = cls.work / "pair.hack"
        run(HACK_CC, "-O0", cls.source, "-o", cls.elf)
        run(HACK_CC, "-O0", cls.source, "-o", cls.rom)

    def result(self, program, *options):
        out = run(HACKEMU, *options, "-d", "R13", program).stdout
        return int(re.search(r"\]\s*=\s*(-?\d+)", out).group(1)) & 0xFFFF

    def test_all_formats_run(self):
        want = (100000 + 8) & 0xFFFF
        for suffix in ("elf", "hex", "hack"):
            target = self.work / f"out.{suffix}"
            run(HACK_CC, "-O0", self.source, "-o", target)
            self.assertEqual(self.result(target), want, suffix)
        run(HACK_CC, "-O0", self.source, "-o", self.work / "out.bin")
        self.assertEqual(self.result(self.work / "out.bin", "-B"), want)

    def test_conversions_keep_every_word(self):
        words = [random.Random(1).randrange(65536) for _ in range(32768)]
        text = "".join(f"{w:016b}\n" for w in words)
        for size in (1, 7, 8, 9, 32768):
            first = self.work / "a.hack"
            first.write_text("".join(text.splitlines(True)[:size]))
            chain = [first]
            for suffix in ("hex", "elf", "bin", "hex", "bin", "elf", "hack"):
                chain.append(self.work / f"b{len(chain)}.{suffix}")
                tool("objcopy", chain[-2], chain[-1])
            self.assertEqual(chain[-1].read_text(), first.read_text())
        tool("objcopy", chain[-1], self.work / "v.mem")
        self.assertEqual([int(x, 16) for x in (self.work / "v.mem").read_text().split()], words)

    def test_intel_hex_as_others_read_it(self):
        if not shutil.which("objcopy"):
            self.skipTest("no objcopy")
        tool("objcopy", self.rom, self.work / "h.hex")
        tool("objcopy", self.rom, self.work / "h.bin")
        run("objcopy", "-I", "ihex", "-O", "binary", self.work / "h.hex", self.work / "host.bin")
        self.assertEqual((self.work / "host.bin").read_bytes(), (self.work / "h.bin").read_bytes())

    def test_damaged_hex_is_refused(self):
        good = ":0400000000010002F9\n:00000001FF\n"
        for bad, message in ((good.replace("F9", "F8"), "checksum"),
                             (good.replace(":00000001FF\n", ""), "end-of-file"),
                             (good.replace(":04", ":05"), "record"),
                             (":020000040001F9\n" + good, "outside")):
            path = self.work / "bad.hex"
            path.write_text(bad)
            result = run(HACKEMU, path, check=False)
            self.assertEqual(result.returncode, 1)
            self.assertIn(message, result.stderr)

    def test_damaged_elf_does_no_harm(self):
        good = self.elf.read_bytes()
        rng = random.Random(3)
        path = self.work / "bad.elf"
        for i in range(150):
            data = bytearray(good)
            for _ in range(rng.randrange(1, 12)):
                data[rng.randrange(len(data))] = rng.randrange(256)
            path.write_bytes(data if i % 3 else data[:rng.randrange(len(data))])
            for command in (("readelf", "-aw"), ("objdump", "-dSx"), ("nm",)):
                result = subprocess.run([BIN / f"hack-{command[0]}", *command[1:], path],
                                        capture_output=True, timeout=20)
                self.assertIn(result.returncode, (0, 1), (i, command, result.stderr))

    def test_nm_and_size(self):
        names = {line.split()[-1]: line.split()[:-1] for line in
                 tool("nm", "-S", self.elf).splitlines()}
        self.assertEqual(names["main"][2], "T")
        self.assertEqual(names["twice"][2], "t")
        self.assertEqual(names["head"][1:], ["0003", "B"])
        self.assertEqual(names["total"][1:], ["0002", "b"])
        words = len(self.rom.read_text().split())
        self.assertRegex(tool("size", self.elf), rf"(?m)^\s*{words}\s")

    def test_objdump(self):
        text = tool("objdump", "-S", "-j", "twice", self.elf)
        self.assertIn("<twice>:", text)
        self.assertIn("\tint result = x + x;", text)
        self.assertNotIn("<main>:", text)
        self.assertRegex(tool("objdump", "-d", self.elf), r"@\d+ +// <twice>")
        self.assertIn("// <twice>", tool("objdump", "-d", self.elf))
        # every word is there, in formats without symbols as well
        tool("objcopy", self.rom, self.work / "plain.hex")
        for path in (self.elf, self.work / "plain.hex"):
            words = re.findall(r"(?m)^ *[0-9a-f]+:\t([0-9a-f]{4})\t", tool("objdump", "-d", path))
            self.assertEqual([f"{int(w, 16):016b}" for w in words], self.rom.read_text().split())

    def test_disassembly_agrees_with_hackasm(self):
        rom = self.work / "all.hack"
        rom.write_text("".join(f"{w:016b}\n" for w in range(0xE000, 0x10000)))
        ours = re.findall(r"(?m)^ *[0-9a-f]+:\t[0-9a-f]{4}\t(\S+)", tool("objdump", "-d", rom))
        theirs = run(HACKASM, "dis", "--labels", "none", "--no-addr", "--no-bin", rom).stdout.split("\n")
        theirs = [line.strip().replace("//", "").strip() for line in theirs if line.strip()]
        self.assertEqual(len(ours), 0x2000)
        self.assertEqual([x if x != ".word" else "<invalid>" for x in ours],
                         [x.split()[0] for x in theirs])

    def test_addr2line(self):
        address = {line.split()[-1]: line.split()[0] for line in
                   tool("nm", self.elf).splitlines()}["twice"]
        out = tool("addr2line", "-f", "-e", self.elf, "0x" + address)
        self.assertEqual(out, f"twice\n{self.source}:5\n")

    def test_strip(self):
        small, smaller = self.work / "g.elf", self.work / "s.elf"
        tool("strip", "-g", "-o", small, self.elf)
        tool("strip", "-o", smaller, self.elf)
        self.assertLess(smaller.stat().st_size, small.stat().st_size)
        self.assertLess(small.stat().st_size, self.elf.stat().st_size)
        self.assertIn(" T main", tool("nm", small))
        self.assertNotIn(".debug", tool("readelf", "-S", small))
        self.assertNotIn(".symtab", tool("readelf", "-S", smaller))
        self.assertEqual(self.result(smaller), self.result(self.elf))

    def test_readelf(self):
        text = tool("readelf", "-aw", self.elf)
        self.assertIn("nand2tetris Hack", text)
        self.assertRegex(text, r"struct pair, 3 words")
        self.assertRegex(text, r"\+1  next: struct pair \*")
        self.assertRegex(text, r"\+2  hi: unsigned, bits 3-7")
        self.assertRegex(text, r"RAM\[\d+\] total: long")
        self.assertRegex(text, r"twice\(\) returning int")

    def test_host_readelf_understands_the_dwarf(self):
        if not shutil.which("readelf"):
            self.skipTest("no readelf")
        for option in ("-aW", "--debug-dump"):
            result = run("readelf", option, self.elf)
            self.assertEqual(result.stderr, "")
        self.assertIn("DW_TAG_structure_type", result.stdout)

    def test_host_gdb_understands_the_types(self):
        if not shutil.which("gdb"):
            self.skipTest("no gdb")
        out = run("gdb", "-nx", "-batch", "-ex", "ptype struct pair", "-ex",
                  "info line twice", self.elf).stdout
        self.assertRegex(out, r"unsigned int hi : 5;")
        self.assertIn("Line 5 of", out)

    def test_assembly_programs(self):
        asm = self.work / "loop.asm"
        asm.write_text("// count\n@5\nD=A\n@n\nM=D\n(LOOP)\n@n\nMD=M-1\n@LOOP\nD;JGT\n(END)\n@END\n0;JMP\n")
        run(HACKASM, "asm", asm, "-o", self.work / "loop.hack", "-g")
        elf = self.work / "loop.elf"
        tool("objcopy", self.work / "loop.hack", elf)
        self.assertRegex(tool("nm", elf), r"0004 T LOOP")
        self.assertIn("<LOOP>:\n(LOOP)\n@n\n", tool("objdump", "-S", elf))
        self.assertEqual(tool("addr2line", "-e", elf, "6"), f"{asm}:9\n")


if __name__ == "__main__":
    unittest.main()
