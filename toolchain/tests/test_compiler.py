import random
import re
import subprocess
import tempfile
import unittest
from pathlib import Path

import emulator

ROOT = Path(__file__).resolve().parents[2]
DRIVER = ROOT / "scripts" / "hack-cc"
EMULATOR = emulator.HACKEMU


class CompilerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not DRIVER.is_file():
            raise RuntimeError(f"missing compiler driver: {DRIVER}")
        emulator.build()

    def run_sources(self, source_texts, max_cycles=1000000, extra_args=None):
        work = ROOT / "toolchain" / "tests"
        token = self._testMethodName
        extra_args = extra_args or []
        sources = [
            work / f".hackcc_{token}_{index}.c"
            for index in range(len(source_texts))
        ]
        rom = work / f".hackcc_{token}.hack"
        try:
            for source, text in zip(sources, source_texts):
                source.write_text(text)
            subprocess.run(
                [str(DRIVER), *(str(source) for source in sources),
                 *extra_args, "-o", str(rom)],
                check=True,
                capture_output=True,
                text=True,
            )
            result = subprocess.run(
                [str(EMULATOR), "-n", str(max_cycles), "-d", "R13", str(rom)],
                check=True,
                capture_output=True,
                text=True,
            )
            match = re.search(r"RAM\[\s*13\]\s*=\s*(-?\d+)", result.stdout)
            self.assertIsNotNone(match, result.stdout)
            self.assertTrue(Path(str(rom) + ".map").is_file())
            return int(match.group(1)) & 0xFFFF
        finally:
            for path in (*sources, rom, Path(str(rom) + ".map")):
                path.unlink(missing_ok=True)

    def run_source(self, source_text, max_cycles=1000000, extra_args=None):
        return self.run_sources([source_text], max_cycles, extra_args)

    def test_constant_returns_survive_assemble_and_execute(self):
        for expression, expected in (
            ("0", 0),
            ("42", 42),
            ("-1", 0xFFFF),
            ("-32768", 0x8000),
            ("0x8000", 0x8000),
            ("0xFFFF", 0xFFFF),
        ):
            with self.subTest(expression=expression):
                result = self.run_source(
                    f"int main(void) {{ return {expression}; }}\n"
                )
                self.assertEqual(result, expected)

    def test_local_arithmetic_and_bitwise_operations(self):
        cases = (
            ("a + b", 150),
            ("a - b", 30),
            ("a & b", 0x18),
            ("a | b", 0x7E),
            ("a ^ b", 0x66),
            ("~a", 0xFFA5),
            ("-a", 0xFFA6),
        )
        for expression, expected in cases:
            with self.subTest(expression=expression):
                source = (
                    "int main(void) { int a = 0x5A; int b = 0x3C; "
                    f"return {expression}; }}\n"
                )
                self.assertEqual(self.run_source(source), expected)

    def test_signed_and_unsigned_branches(self):
        cases = (
            (
                "int a = -32768; int b = 1; "
                "if (a < b) return 7; return 9;",
                7,
            ),
            (
                "unsigned int a = 0xFFFF; unsigned int b = 1; "
                "if (a > b) return 11; return 9;",
                11,
            ),
            (
                "int a = 5; int b = 3; if (a > b) return a - b; return b;",
                2,
            ),
        )
        for body, expected in cases:
            with self.subTest(source=body):
                self.assertEqual(
                    self.run_source(f"int main(void) {{ {body} }}\n"),
                    expected,
                )

    def test_shift_operations(self):
        source = (
            "int main(void) { int a = 3; unsigned int u = 0x8001; "
            "int s = -16; return (a << 3) + (u >> 1) + (s >> 2); }\n"
        )
        self.assertEqual(self.run_source(source), 24 + 0x4000 - 4)

    def test_unsigned_division_and_modulo(self):
        source = (
            "int main(void) { unsigned int a = 100; unsigned int b = 7; "
            "return (a / b) * 10 + (a % b); }\n"
        )
        self.assertEqual(self.run_source(source), 142)

    def test_signed_division_and_modulo(self):
        source = (
            "int main(void) { int a = -100; int b = 7; "
            "return (a / b) * 10 + (a % b); }\n"
        )
        self.assertEqual(self.run_source(source), 0xFF72)

    def test_signed_division_sign_edges(self):
        cases = (
            ("int a = -100; int b = 7; return a / b;", 0xFFF2),
            ("int a = 100; int b = -7; return a / b;", 0xFFF2),
            ("int a = -100; int b = -7; return a / b;", 14),
            ("int a = -100; int b = 7; return a % b;", 0xFFFE),
            ("int a = 100; int b = -7; return a % b;", 2),
            ("int a = -100; int b = -7; return a % b;", 0xFFFE),
        )
        for body, expected in cases:
            with self.subTest(source=body):
                self.assertEqual(
                    self.run_source(f"int main(void) {{ {body} }}\n"),
                    expected,
                )

    def test_division_by_zero_is_bounded(self):
        # Undefined in C: it only has to come to an end. These are the
        # results of the helpers in hack_rt.s.
        cases = (
            ("int a = 100; int b = 0; return a / b;", 65535),
            ("unsigned int a = 100; unsigned int b = 0; return a % b;", 100),
            ("int a = -100; int b = 0; return a / b;", 1),
        )
        for body, expected in cases:
            with self.subTest(source=body):
                self.assertEqual(
                    self.run_source(f"int main(void) {{ {body} }}\n"),
                    expected,
                )

    def test_large_unsigned_division(self):
        source = (
            "int main(void) { unsigned int a = 0xFFFF; unsigned int b = 7; "
            "return (a / b) * 10 + (a % b); }\n"
        )
        self.assertEqual(self.run_source(source), 93621 & 0xFFFF)

    def test_32_bit_local_constants_add_and_compare(self):
        source = (
            "int main(void) { long x = 65535L + 1L; "
            "long y = 65536L; if (x == y) return 47; return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 47)

    def test_32_bit_local_subtract_and_compare(self):
        source = (
            "int main(void) { long x = 65536L - 1L; "
            "long y = 65535L; if (x == y) return 48; return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 48)

    def test_32_bit_global_constant(self):
        source = (
            "long value = 65537L; "
            "int main(void) { return value; }\n"
        )
        self.assertEqual(self.run_source(source), 1)

    def test_32_bit_function_parameter_and_return(self):
        source = (
            "long ident(long x) { return x; } "
            "int main(void) { long y = ident(65537L); return y; }\n"
        )
        self.assertEqual(self.run_source(source), 1)

    def test_16_bit_values_extend_correctly_to_long(self):
        cases = (
            (
                "int input(void) { return -1; } "
                "long widen(int x) { return x; } "
                "int main(void) { long y = widen(input()); "
                "if (y == -1L) return 61; return 0; }\n",
                61,
            ),
            (
                "unsigned int input(void) { return 65535U; } "
                "unsigned long widen(unsigned int x) { return x; } "
                "int main(void) { unsigned long y = widen(input()); "
                "if (y == 65535UL) return 62; return 0; }\n",
                62,
            ),
        )
        for source, expected in cases:
            with self.subTest(source=source):
                self.assertEqual(self.run_source(source), expected)

    def test_32_bit_call_argument_and_return_conversions(self):
        source = (
            "long widen_signed(int value) { return value; } "
            "unsigned long widen_unsigned(unsigned int value) { return value; } "
            "long identity_long(long value) { return value; } "
            "int narrow_signed(long value) { return (int)value; } "
            "unsigned int narrow_unsigned(unsigned long value) "
            "{ return (unsigned int)value; } "
            "int main(void) { long signed_result; unsigned long unsigned_result; "
            "signed_result = widen_signed(-32768); "
            "if (signed_result != -32768L) return 195; "
            "unsigned_result = widen_unsigned(65535U); "
            "if (unsigned_result != 65535UL) return 196; "
            "if (narrow_signed(identity_long(0x12348001L)) != -32767) "
            "return 197; "
            "if (narrow_unsigned(identity_long(0x1234FFFFL)) != 0xFFFFU) "
            "return 198; "
            "if (narrow_signed(identity_long(-1L)) != -1) return 199; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_32_bit_cross_translation_unit_call_and_global(self):
        main_source = (
            "extern unsigned long shared_value; "
            "unsigned long transform(unsigned long value); "
            "int main(void) { "
            "if (transform(0xFFFFFFFEUL) != 0x0000FFFFUL) return 216; "
            "return 0; }\n"
        )
        library_source = (
            "unsigned long shared_value = 65537UL; "
            "unsigned long transform(unsigned long value) "
            "{ return value + shared_value; }\n"
        )
        self.assertEqual(
            self.run_sources([main_source, library_source]),
            0,
        )

    def test_32_bit_ordered_comparisons(self):
        cases = (
            ("long x = 65537L; long y = 65536L; if (x > y) return 51; return 0;", 51),
            ("long x = 65535L; long y = 65536L; if (x < y) return 52; return 0;", 52),
            ("unsigned long x = 65537UL; unsigned long y = 65536UL; "
             "if (x >= y) return 53; return 0;", 53),
        )
        for body, expected in cases:
            with self.subTest(source=body):
                self.assertEqual(
                    self.run_source(f"int main(void) {{ {body} }}\n"),
                    expected,
                )

    def test_32_bit_signed_unsigned_comparison_boundaries(self):
        source = (
            "int signed_less(long a, long b) { return a < b; } "
            "int signed_greater(long a, long b) { return a > b; } "
            "int unsigned_less(unsigned long a, unsigned long b) "
            "{ return a < b; } "
            "int unsigned_greater(unsigned long a, unsigned long b) "
            "{ return a > b; } "
            "int main(void) { long min, max; unsigned long high, top, zero; "
            "min = -2147483647L - 1L; max = 2147483647L; "
            "high = 0x80000000UL; top = 0xFFFFFFFFUL; zero = 0UL; "
            "if (!signed_less(min, -1L)) return 143; "
            "if (!signed_less(-1L, 0L)) return 144; "
            "if (!signed_greater(max, 1L)) return 145; "
            "if (signed_less(max, min)) return 146; "
            "if (!unsigned_less(zero, high)) return 147; "
            "if (!unsigned_less(high, top)) return 148; "
            "if (!unsigned_greater(top, high)) return 149; "
            "if (unsigned_less(top, zero)) return 150; "
            "if (zero) return 151; "
            "if (!high) return 152; "
            "if (!top) return 153; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_32_bit_variable_shifts_and_nested_calls(self):
        source = (
            "unsigned long identity(unsigned long value) { return value; } "
            "unsigned long left_shift(unsigned long value, unsigned int count) "
            "{ return value << count; } "
            "unsigned long logical_right(unsigned long value, "
            "unsigned int count) { return value >> count; } "
            "long arithmetic_right(long value, unsigned int count) "
            "{ return value >> count; } "
            "unsigned long left_shift_long_count(unsigned long value, "
            "long count) { return value << count; } "
            "long arithmetic_right_long_count(long value, long count) "
            "{ return value >> count; } "
            "unsigned int shift16_long_count(unsigned int value, long count) "
            "{ return value << count; } "
            "unsigned long add_two(unsigned long a, unsigned long b) "
            "{ return a + b; } "
            "long sum_to(long n) { if (n == 0L) return 0L; "
            "return n + sum_to(n - 1L); } "
            "int main(void) { unsigned int count; long minimum, wide_count; "
            "count = 0U; "
            "if (left_shift(0x12345678UL, count) != 0x12345678UL) return 154; "
            "count = 4U; "
            "if (left_shift(0x12345678UL, count) != 0x23456780UL) return 155; "
            "count = 31U; "
            "if (left_shift(1UL, count) != 0x80000000UL) return 156; "
            "if (logical_right(0x80000000UL, count) != 1UL) return 157; "
            "minimum = -2147483647L - 1L; "
            "if (arithmetic_right(minimum, count) != -1L) return 158; "
            "count = 1U; "
            "if (arithmetic_right(-5L, count) != -3L) return 159; "
            "wide_count = 31L; "
            "if (left_shift_long_count(1UL, wide_count) != 0x80000000UL) "
            "return 171; "
            "if (arithmetic_right_long_count(minimum, wide_count) != -1L) "
            "return 172; "
            "if (shift16_long_count(0x8001U, 1L) != 2U) return 173; "
            "if ((1L << 31) != (-2147483647L - 1L)) return 207; "
            "if ((0x40000000L << 1) != (-2147483647L - 1L)) return 208; "
            "if (add_two(identity(0xFFFFFFFFUL), identity(1UL)) != 0UL) "
            "return 160; "
            "if (add_two(identity(left_shift(1UL, 31U)), "
            "identity(0x80000000UL)) != 0UL) return 161; "
            "if (sum_to(100L) != 5050L) return 181; "
            "return 0; }\n"
        )
        shift_cases = []
        shift_value = 0xD2345678
        signed_shift_value = -0x12345678
        for count in range(32):
            code = 210 + count * 3
            shift_cases.extend((
                f"if (left_shift(0x{shift_value:08X}UL, {count}U) != "
                f"0x{(shift_value << count) & 0xFFFFFFFF:08X}UL) "
                f"return {code}; ",
                f"if (logical_right(0x{shift_value:08X}UL, {count}U) != "
                f"0x{shift_value >> count:08X}UL) return {code + 1}; ",
                f"if (arithmetic_right({signed_shift_value}L, {count}U) != "
                f"{signed_shift_value >> count}L) return {code + 2}; ",
            ))
        source = source.replace(
            "return 0; }\n", "".join(shift_cases) + "return 0; }\n", 1
        )
        self.assertEqual(self.run_source(source, max_cycles=3000000), 0)

    def test_32_bit_global_and_local_arrays_and_sizeof(self):
        source = (
            "long signed_values[3] = { -2147483647L - 1L, "
            "0x12345678L, 2147483647L }; "
            "unsigned long unsigned_values[2] = { 0xFFFFFFFFUL, "
            "0x80000000UL }; "
            "unsigned long zero_values[2]; "
            "int main(void) { long local_values[2]; unsigned int index; "
            "if (sizeof(long) != 2) return 162; "
            "if (sizeof(unsigned long) != 2) return 163; "
            "if (signed_values[0] != (-2147483647L - 1L)) return 164; "
            "if (signed_values[1] != 0x12345678L) return 165; "
            "if (signed_values[2] != 2147483647L) return 166; "
            "if (unsigned_values[0] != 0xFFFFFFFFUL) return 167; "
            "if (unsigned_values[1] != 0x80000000UL) return 168; "
            "if (zero_values[0] != 0UL || zero_values[1] != 0UL) "
            "return 213; "
            "local_values[0] = signed_values[2]; index = 1U; "
            "local_values[index] = signed_values[0]; "
            "if (local_values[0] != 2147483647L) return 169; "
            "if (local_values[1] != (-2147483647L - 1L)) return 170; "
            "{ long *cursor; cursor = &local_values[0]; "
            "cursor[1] = signed_values[1]; "
            "if (*cursor != 2147483647L) return 182; "
            "if (*(cursor + 1) != 0x12345678L) return 183; } "
            "index = 2U; signed_values[index] = -1L; "
            "if (signed_values[2] != -1L) return 206; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_32_bit_indirect_right_operands_preserve_pointer_scratch(self):
        source = (
            "int main(void) { long values[2]; long *pointer; long left; "
            "values[0] = 65543L; values[1] = 9L; pointer = &values[0]; "
            "left = 65536L; "
            "if (left + *pointer != 131079L) return 231; "
            "if (left - *pointer != -7L) return 232; "
            "if (left * *pointer != 458752L) return 233; "
            "if (left / *pointer != 0L) return 234; "
            "if (left % *pointer != 65536L) return 235; "
            "if (left > *pointer) return 236; "
            "if (*pointer != 65543L) return 237; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_32_bit_static_local_state(self):
        source = (
            "long next_value(void) { static long value = 65535L; "
            "value++; return value; } "
            "int main(void) { "
            "if (next_value() != 65536L) return 214; "
            "if (next_value() != 65537L) return 215; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_32_bit_increment_and_compound_assignment(self):
        source = (
            "int main(void) { unsigned long value; long signed_value; "
            "long previous; "
            "value = 0xFFFFFFFFUL; value++; "
            "if (value != 0UL) return 184; "
            "value = 65535UL; value <<= 1; "
            "if (value != 131070UL) return 185; "
            "value |= 0x80000000UL; "
            "if (value != 0x8001FFFEUL) return 186; "
            "value ^= 0x80000000UL; "
            "if (value != 0x0001FFFEUL) return 187; "
            "value *= 2UL; if (value != 0x0003FFFCUL) return 188; "
            "value /= 2UL; if (value != 0x0001FFFEUL) return 189; "
            "value %= 65537UL; if (value != 65533UL) return 190; "
            "value &= 0x0000FFFFUL; "
            "if (value != 65533UL) return 193; "
            "value <<= 1; value >>= 1; "
            "if (value != 65533UL) return 194; "
            "signed_value = -2147483647L; "
            "previous = signed_value--; "
            "if (previous != -2147483647L) return 191; "
            "if (signed_value != (-2147483647L - 1L)) return 192; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_32_bit_unary_negation_and_complement(self):
        source = (
            "int main(void) { long x = 65536L; "
            "if (-x != -65536L) return 85; "
            "x = 65537L; if (-x != -65537L) return 86; "
            "x = -65536L; if (-x != 65536L) return 87; "
            "x = 0L; if (-x != 0L) return 88; "
            "x = 0x12345678L; if (~x != -305419897L) return 89; "
            "x = -2147483647L - 1L; if (~x != 2147483647L) return 205; "
            "x = 65535L; if (~x != -65536L) return 90; "
            "unsigned long u = 0x00010000UL; "
            "if (-u != 0xFFFF0000UL) return 91; "
            "u = 0x12345678UL; if (~u != 0xEDCBA987UL) return 92; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_32_bit_unsigned_multiplication_boundaries(self):
        source = (
            "int main(void) { unsigned long a, b; "
            "a = 65535UL; b = 65537UL; "
            "if (a * b != 0xFFFFFFFFUL) return 93; "
            "a = 0x12345678UL; b = 16UL; "
            "if (a * b != 0x23456780UL) return 94; "
            "a = 0xFFFFFFFFUL; b = 0xFFFFFFFFUL; "
            "if (a * b != 1UL) return 95; "
            "a = 0x80000000UL; b = 2UL; "
            "if (a * b != 0UL) return 96; "
            "long x = -12345L; if (x * 7L != -86415L) return 116; "
            "x = -2147483647L - 1L; "
            "if (x * 1L != (-2147483647L - 1L)) return 200; "
            "x = 2147483647L; if (x * -1L != -2147483647L) return 201; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_32_bit_shifts_cross_word_boundary(self):
        source = (
            "int main(void) { unsigned long u = 1UL; "
            "if ((u << 31) != 0x80000000UL) return 97; "
            "u = 0x12345678UL; if ((u << 4) != 0x23456780UL) return 98; "
            "u = 0x87654321UL; if ((u >> 4) != 0x08765432UL) return 99; "
            "u = 0x80000000UL; if ((u >> 16) != 0x8000UL) return 100; "
            "u = 0x80000000UL; if ((u >> 31) != 1UL) return 101; "
            "long s = -16L; if ((s >> 2) != -4L) return 102; "
            "s = -65536L; if ((s >> 16) != -1L) return 103; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_32_bit_unsigned_division_and_modulo(self):
        source = (
            "int main(void) { unsigned long a = 0xFFFFFFFEUL; "
            "unsigned long b = 65537UL; "
            "if (a / b != 65534UL) return 104; "
            "if (a % b != 65536UL) return 105; "
            "a = 0x80000000UL; b = 3UL; "
            "if (a / b != 0x2AAAAAAAUL) return 106; "
            "if (a % b != 2UL) return 107; "
            "a = 0xFFFFFFFFUL; b = 0x80000000UL; "
            "if (a / b != 1UL) return 117; "
            "if (a % b != 0x7FFFFFFFUL) return 118; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_32_bit_signed_division_and_modulo_signs(self):
        source = (
            "int main(void) { long a = -100000L; long b = 300L; "
            "if (a / b != -333L) return 108; "
            "if (a % b != -100L) return 109; "
            "a = 100000L; b = -300L; "
            "if (a / b != -333L) return 110; "
            "if (a % b != 100L) return 111; "
            "a = -100000L; b = -300L; "
            "if (a / b != 333L) return 112; "
            "if (a % b != -100L) return 113; "
            "a = -2147483647L - 1L; b = 3L; "
            "if (a / b != -715827882L) return 114; "
            "if (a % b != -2L) return 115; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_32_bit_arithmetic_differential(self):
        rng = random.Random(0xC89)
        pairs = [
            (0xFFFFFFFF, 0x80000000),
            (0x7FFFFFFF, 0x10001),
            (0x12345678, 0x87654321),
        ]
        pairs.extend(
            (rng.getrandbits(32), rng.randrange(1, 1 << 32))
            for _ in range(2)
        )
        statements = ["unsigned long a, b;"]
        for index, (left, right) in enumerate(pairs):
            code = index * 8 + 1
            shift = rng.randrange(32)
            statements.extend((
                f"a = 0x{left:08X}UL; b = 0x{right:08X}UL;",
                f"if (a + b != 0x{(left + right) & 0xFFFFFFFF:08X}UL) return {code};",
                f"if (a - b != 0x{(left - right) & 0xFFFFFFFF:08X}UL) return {code + 1};",
                f"if (a * b != 0x{(left * right) & 0xFFFFFFFF:08X}UL) return {code + 2};",
                f"if (a / b != 0x{left // right:08X}UL) return {code + 3};",
                f"if (a % b != 0x{left % right:08X}UL) return {code + 4};",
                f"if ((a << {shift}) != 0x{(left << shift) & 0xFFFFFFFF:08X}UL) return {code + 5};",
                f"if ((a >> {shift}) != 0x{left >> shift:08X}UL) return {code + 6};",
            ))
        signed_pairs = [
            (-0x80000000, 3),
            (0x7FFFFFFF, -32768),
            (-123456789, 12345),
            (rng.randrange(-30000, 30001), rng.randrange(1, 30001)),
        ]
        statements.append("long x, y;")

        def signed_literal(value):
            if value == -0x80000000:
                return "(-2147483647L - 1L)"
            return f"{value}L"

        for index, (left, right) in enumerate(signed_pairs):
            code = 40 + index * 7
            shift = rng.randrange(32)
            quotient = abs(left) // abs(right)
            if (left < 0) != (right < 0):
                quotient = -quotient
            remainder = left - quotient * right
            statements.append(f"x = {signed_literal(left)}; y = {right}L;")
            statements.extend((
                f"if (x / y != {signed_literal(quotient)}) return {code};",
                f"if (x % y != {signed_literal(remainder)}) return {code + 1};",
                f"if ((x >> {shift}) != {signed_literal(left >> shift)}) return {code + 2};",
            ))
            for operator, result, offset in (
                ("+", left + right, 3),
                ("-", left - right, 4),
                ("*", left * right, 5),
            ):
                if -0x80000000 <= result <= 0x7FFFFFFF:
                    statements.append(
                        f"if (x {operator} y != {signed_literal(result)}) "
                        f"return {code + offset};"
                    )
            if left >= 0 and left <= (0x7FFFFFFF >> shift):
                statements.append(
                    f"if ((x << {shift}) != {signed_literal(left << shift)}) "
                    f"return {code + 6};"
                )
        source = "int main(void) {" + "".join(statements) + "return 0; }\n"
        self.assertEqual(self.run_source(source, max_cycles=5000000), 0)

    def test_32_bit_seeded_function_differential(self):
        rng = random.Random(0x32C89)
        source = (
            "unsigned long add_u(unsigned long a, unsigned long b) "
            "{ return a + b; } "
            "unsigned long sub_u(unsigned long a, unsigned long b) "
            "{ return a - b; } "
            "unsigned long mul_u(unsigned long a, unsigned long b) "
            "{ return a * b; } "
            "unsigned long div_u(unsigned long a, unsigned long b) "
            "{ return a / b; } "
            "unsigned long mod_u(unsigned long a, unsigned long b) "
            "{ return a % b; } "
            "long add_s(long a, long b) { return a + b; } "
            "long sub_s(long a, long b) { return a - b; } "
            "long mul_s(long a, long b) { return a * b; } "
            "long div_s(long a, long b) { return a / b; } "
            "long mod_s(long a, long b) { return a % b; } "
            "int main(void) { "
        )
        statements = []
        unsigned_pairs = [
            (0, 1),
            (0xFFFFFFFF, 1),
            (0x80000000, 0x7FFFFFFF),
            (0x7FFFFFFF, 0x80000001),
        ]
        unsigned_pairs.extend(
            (rng.getrandbits(32), rng.randrange(1, 1 << 32))
            for _ in range(8)
        )
        for index, (left, right) in enumerate(unsigned_pairs):
            code = index * 5 + 1
            expected = (
                (left + right) & 0xFFFFFFFF,
                (left - right) & 0xFFFFFFFF,
                (left * right) & 0xFFFFFFFF,
                left // right,
                left % right,
            )
            for name, result, offset in zip(
                ("add_u", "sub_u", "mul_u", "div_u", "mod_u"),
                expected,
                range(5),
            ):
                statements.append(
                    f"if ({name}(0x{left:08X}UL, 0x{right:08X}UL) "
                    f"!= 0x{result:08X}UL) return {code + offset}; "
                )

        signed_pairs = [
            (-0x80000000, 1),
            (0x7FFFFFFF, -1),
        ]
        signed_pairs.extend(
            (rng.randrange(-40000, 40001), rng.choice(
                tuple(range(-40000, 0)) + tuple(range(1, 40001))
            ))
            for _ in range(8)
        )

        def signed_literal(value):
            if value == -0x80000000:
                return "(-2147483647L - 1L)"
            return f"{value}L"

        for index, (left, right) in enumerate(signed_pairs):
            code = 70 + index * 5
            quotient = abs(left) // abs(right)
            if (left < 0) != (right < 0):
                quotient = -quotient
            expected = (
                left + right,
                left - right,
                left * right,
                quotient,
                left - quotient * right,
            )
            for name, result, offset in zip(
                ("add_s", "sub_s", "mul_s", "div_s", "mod_s"),
                expected,
                range(5),
            ):
                if not -0x80000000 <= result <= 0x7FFFFFFF:
                    continue
                statements.append(
                    f"if ({name}({signed_literal(left)}, "
                    f"{signed_literal(right)}) != {signed_literal(result)}) "
                    f"return {code + offset}; "
                )
        source += "".join(statements) + "return 0; }\n"
        self.assertEqual(self.run_source(source, max_cycles=5000000), 0)

    def test_integer_conversion_boundaries(self):
        source = (
            "enum Boundary { ENUM_MIN = -32768, ENUM_MAX = 32767 }; "
            "int main(void) { enum Boundary enum_value; "
            "int signed_value; unsigned int unsigned_value; "
            "long wide; unsigned long unsigned_wide; int narrow; "
            "unsigned int narrow_unsigned; "
            "char plain_char; signed char signed_char; "
            "unsigned char unsigned_char; short signed_short; "
            "unsigned short unsigned_short; "
            "enum_value = ENUM_MIN; wide = enum_value; "
            "if (wide != -32768L) return 229; "
            "enum_value = ENUM_MAX; wide = enum_value; "
            "if (wide != 32767L) return 230; "
            "signed_value = -32768; wide = signed_value; "
            "if (wide != -32768L) return 119; "
            "plain_char = -1; wide = plain_char; "
            "if (wide != -1L) return 217; "
            "signed_char = -32768; wide = signed_char; "
            "if (wide != -32768L) return 218; "
            "unsigned_char = 65535U; wide = unsigned_char; "
            "if (wide != 65535L) return 219; "
            "unsigned_wide = unsigned_char; "
            "if (unsigned_wide != 65535UL) return 220; "
            "signed_short = -32768; wide = signed_short; "
            "if (wide != -32768L) return 221; "
            "unsigned_short = 65535U; wide = unsigned_short; "
            "if (wide != 65535L) return 222; "
            "unsigned_wide = unsigned_short; "
            "if (unsigned_wide != 65535UL) return 223; "
            "signed_value = -1; wide = signed_value; "
            "if (wide != -1L) return 120; "
            "unsigned_value = 65535U; wide = unsigned_value; "
            "if (wide != 65535L) return 121; "
            "unsigned_wide = unsigned_value; "
            "if (unsigned_wide != 65535UL) return 137; "
            "unsigned_value = (unsigned int)signed_value; "
            "if (unsigned_value != 0xFFFFU) return 138; "
            "signed_value = (int)unsigned_value; "
            "if (signed_value != -1) return 139; "
            "unsigned_wide = (unsigned long)signed_value; "
            "if (unsigned_wide != 0xFFFFFFFFUL) return 122; "
            "wide = -1L; unsigned_wide = (unsigned long)wide; "
            "if (unsigned_wide != 0xFFFFFFFFUL) return 135; "
            "wide = 0x12348001L; narrow = (int)wide; "
            "if (narrow != -32767) return 123; "
            "if ((char)wide != -32767) return 224; "
            "if ((signed char)wide != -32767) return 225; "
            "if ((short)wide != -32767) return 226; "
            "narrow_unsigned = (unsigned int)wide; "
            "if (narrow_unsigned != 0x8001U) return 124; "
            "if ((unsigned char)wide != 0x8001U) return 227; "
            "if ((unsigned short)wide != 0x8001U) return 228; "
            "wide = -1L; narrow_unsigned = (unsigned int)wide; "
            "if (narrow_unsigned != 0xFFFFU) return 136; "
            "wide = (long)0xFFFFFFFFUL; if (wide != -1L) return 125; "
            "wide = (long)0x80000000UL; "
            "if (wide != (-2147483647L - 1L)) return 126; "
            "unsigned_wide = 0xFFFFFFFFUL; wide = (long)unsigned_wide; "
            "if (wide != -1L) return 140; "
            "narrow = (int)unsigned_wide; if (narrow != -1) return 141; "
            "narrow_unsigned = (unsigned int)unsigned_wide; "
            "if (narrow_unsigned != 0xFFFFU) return 142; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_32_to_16_bit_conversion_preserves_neighboring_object(self):
        source = (
            "int main(void) { int before; long wide; int narrow; int after; "
            "before = 111; wide = 0x12348001L; after = 222; "
            "narrow = (int)wide; "
            "if (narrow != -32767) return 178; "
            "if (before != 111) return 179; "
            "if (after != 222) return 180; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_32_bit_pointer_integer_conversions(self):
        source = (
            "int main(void) { int object; int *pointer; "
            "unsigned long address; long signed_address; "
            "pointer = &object; address = (unsigned long)pointer; "
            "signed_address = (long)pointer; "
            "if (address < 16UL || address >= 16384UL) return 209; "
            "if (signed_address != (long)address) return 210; "
            "if ((address >> 16) != 0UL) return 211; "
            "pointer = (int *)(unsigned int)address; "
            "if (pointer != &object) return 212; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_array_decay_preserves_data_pointer_address(self):
        source = (
            "static int global_values[2] = {31, 47}; "
            "int main(void) { int *global_pointer = global_values; "
            "int local_values[2] = {53, 61}; "
            "int *local_pointer = local_values; "
            "if ((unsigned int)global_values != "
            "(unsigned int)global_pointer) return 257; "
            "if ((unsigned int)local_values != "
            "(unsigned int)local_pointer) return 258; "
            "return *global_pointer + *local_pointer; }\n"
        )
        self.assertEqual(self.run_source(source), 84)

    def test_integer_promotions_and_usual_arithmetic_conversions(self):
        source = (
            "int main(void) { int signed_value; unsigned int unsigned_value; "
            "signed char signed_char; unsigned char unsigned_char; "
            "short signed_short; unsigned short unsigned_short; "
            "long wide; unsigned long unsigned_wide; "
            "signed_value = -1; unsigned_value = 1U; "
            "if (signed_value < unsigned_value) return 127; "
            "if (signed_value + unsigned_value != 0U) return 128; "
            "wide = -1L; "
            "if (!(wide < 65535U)) return 129; "
            "unsigned_wide = 1UL; "
            "if (!(wide > unsigned_wide)) return 130; "
            "if (wide + unsigned_wide != 0UL) return 174; "
            "if (wide * 2UL != 0xFFFFFFFEUL) return 175; "
            "if (wide / 2UL != 0x7FFFFFFFUL) return 176; "
            "if (wide % 2UL != 1UL) return 177; "
            "signed_char = -32768; "
            "if (signed_char + 2 != -32766) return 131; "
            "unsigned_char = 65535U; "
            "if (wide + unsigned_char != 65534L) return 132; "
            "signed_short = -32768; "
            "if (signed_short + 1 != -32767) return 133; "
            "unsigned_short = 65535U; "
            "if (wide + unsigned_short != 65534L) return 134; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_32_bit_unsigned_addition_and_subtraction_boundaries(self):
        source = (
            "long signed_add(long a, long b) { return a + b; } "
            "long signed_sub(long a, long b) { return a - b; } "
            "int main(void) { unsigned long a = 65535UL, b = 1UL, r; "
            "r = a + b; if (r != 65536UL) return 71; "
            "a = 0xFFFFFFFFUL; r = a + b; if (r != 0UL) return 72; "
            "a = 0xFFFFUL; b = 0xFFFFUL; "
            "r = a + b; if (r != 0x1FFFEUL) return 84; "
            "b = 1UL; "
            "a = 65536UL; r = a - b; if (r != 65535UL) return 73; "
            "a = 0UL; r = a - b; if (r != 0xFFFFFFFFUL) return 74; "
            "if (signed_add(-65536L, -1L) != -65537L) return 81; "
            "if (signed_sub(0L, 65536L) != -65536L) return 82; "
            "if (signed_add(-2147483647L - 1L, 1L) != -2147483647L) "
            "return 202; "
            "if (signed_sub(2147483647L, 1L) != 2147483646L) return 203; "
            "if (signed_sub(-2147483647L - 1L, -1L) != -2147483647L) "
            "return 204; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_32_bit_xor_updates_both_words(self):
        source = (
            "int main(void) { unsigned long a = 0xAAAA5555UL; "
            "unsigned long b = 0x0F0FF0F0UL; "
            "return (a ^ b) == 0xA5A5A5A5UL ? 79 : 0; }\n"
        )
        self.assertEqual(self.run_source(source), 79)

    def test_32_bit_function_arguments_preserve_both_words(self):
        source = (
            "unsigned long ident(unsigned long x) { return x; } "
            "unsigned long add(unsigned long a, unsigned long b) "
            "{ return a + b; } "
            "unsigned long increment(unsigned long x) "
            "{ x = x + 1UL; return x; } "
            "unsigned long mixed(unsigned int a, unsigned long b, "
            "unsigned int c) { return b + a + c; } "
            "int main(void) { "
            "if (ident(65535UL) != 65535UL) return 75; "
            "if (ident(65537UL) != 65537UL) return 76; "
            "if (add(2UL, 3UL) != 5UL) return 77; "
            "if (add(65535UL, 1UL) != 65536UL) return 78; "
            "if (increment(65535UL) != 65536UL) return 80; "
            "if (mixed(7U, 65536UL, 5U) != 65548UL) return 83; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_call_frame_mixed_width_nested_and_recursive(self):
        source = (
            "unsigned long ident(unsigned long value) { return value; } "
            "unsigned long pair_sum(unsigned long left, unsigned long right) "
            "{ return ident(left) + ident(right); } "
            "int check_arguments(unsigned int first, unsigned long second, "
            "unsigned int third, unsigned long fourth) { "
            "if (first != 0x1234U) return 1; "
            "if (second != 0x89ABCDEFUL) return 2; "
            "if (third != 0x5678U) return 3; "
            "if (fourth != 0xFEDCBA98UL) return 4; "
            "return 0; } "
            "unsigned long accumulate(unsigned int depth, unsigned long value) "
            "{ if (depth == 0U) return value; "
            "return accumulate(depth - 1U, value + 0x10001UL); } "
            "int main(void) { "
            "if (check_arguments(0x1234U, ident(0x89ABCDEFUL), 0x5678U, "
            "ident(0xFEDCBA98UL)) != 0) return 221; "
            "if (pair_sum(ident(0x12345678UL), ident(0x87654321UL)) "
            "!= 0x99999999UL) return 222; "
            "if (accumulate(4U, 0x12345678UL) != 0x1238567CUL) return 223; "
            "if (pair_sum(0xFFFFFFF0UL, 0x20UL) != 0x10UL) return 224; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_stdarg_reads_mixed_width_arguments_from_right_to_left_frame(self):
        source = (
            "#include <stdarg.h>\n"
            "int touch(void) { return 1; } "
            "unsigned long collect(unsigned int fixed, unsigned long marker, "
            "...) { va_list args; unsigned long first, third; "
            "unsigned int second; "
            "va_start(args, marker); "
            "first = va_arg(args, unsigned long); "
            "second = va_arg(args, unsigned int); "
            "if (touch() != 1) return 5; "
            "third = va_arg(args, unsigned long); "
            "va_end(args); "
            "return (unsigned long)fixed + marker + first + "
            "(unsigned long)second + third; } "
            "int main(void) { "
            "if (collect(0x1234U, 0xABCDEF01UL, 0x12345678UL, 7U, "
            "0xFEDCBA98UL) != 0xBCDF124CUL) return 225; "
            "if (collect(1U, 2UL, 3UL, 4U, 5UL) != 15UL) return 226; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_struct_hidden_results_and_by_value_arguments(self):
        source = (
            "struct Record { unsigned int tag; unsigned long value; int tail; }; "
            "struct Record make_record(unsigned int tag, unsigned long value, "
            "int tail) { struct Record result; result.tag = tag; "
            "result.value = value; result.tail = tail; return result; } "
            "struct Record identity_record(struct Record value) "
            "{ return value; } "
            "int sum_record(struct Record record) { "
            "return (int)record.tag + (int)record.value + record.tail; } "
            "int change_record(struct Record record) { "
            "record.tag = record.tag + 1U; return (int)record.tag; } "
            "union Payload { unsigned long wide; unsigned int low; }; "
            "struct Record global_record = { 7U, 0x10002UL, -3 }; "
            "struct Record global_records[2] = { "
            "{ 1U, 0x10001UL, 2 }, { 3U, 0x20002UL, 4 } }; "
            "struct Record zero_record; "
            "struct Envelope { unsigned int code; struct Record body; }; "
            "unsigned long consume_payload(union Payload value) "
            "{ return value.wide; } "
            "union Payload make_payload(unsigned long value) { "
            "union Payload result; result.wide = value; return result; } "
            "int main(void) { struct Record first, second; "
            "struct Record local_records[2]; struct Record *pointer; "
            "struct Envelope envelope; union Payload payload; "
            "struct Record auto_initialized = { 12U, 0x10005UL, -2 }; "
            "if (auto_initialized.tag != 12U || "
            "auto_initialized.value != 0x10005UL || "
            "auto_initialized.tail != -2) return 248; "
            "if (global_record.tag != 7U || "
            "global_record.value != 0x10002UL || global_record.tail != -3) "
            "return 238; "
            "if (zero_record.tag != 0U || zero_record.value != 0UL || "
            "zero_record.tail != 0) return 239; "
            "if (global_records[1].tag != 3U || "
            "global_records[1].value != 0x20002UL || "
            "global_records[1].tail != 4) return 240; "
            "local_records[0] = make_record(6U, 0x10003UL, 8); "
            "local_records[1] = make_record(7U, 0x20004UL, 9); "
            "first = local_records[1]; "
            "if (first.tag != 7U || first.value != 0x20004UL || "
            "first.tail != 9) return 246; "
            "envelope.code = 11U; envelope.body = first; "
            "if (envelope.code != 11U || envelope.body.value != 0x20004UL "
            "|| envelope.body.tail != 9) return 247; "
            "first = make_record(10U, 0x10002UL, 3); "
            "if (first.tag != 10U) return 227; "
            "if (first.value != 0x10002UL) return 228; "
            "if (first.tail != 3) return 229; "
            "if (sum_record(first) != 15) return 230; "
            "if (change_record(first) != 11) return 231; "
            "if (first.tag != 10U) return 232; "
            "second = make_record(20U, 0xABCDEFFFUL, -4); "
            "if (sum_record(second) != 20 - 4097 - 4) return 233; "
            "if (sum_record(make_record(5U, 0x10001UL, 6)) != 12) "
            "return 234; "
            "second = identity_record(first); "
            "if (second.tag != 10U || second.value != 0x10002UL || "
            "second.tail != 3) return 241; "
            "first = global_records[1]; "
            "if (first.value != 0x20002UL || first.tail != 4) return 242; "
            "pointer = &first; pointer->value = 0x20003UL; "
            "pointer->tail = -7; "
            "if (first.value != 0x20003UL || first.tail != -7) return 235; "
            "*pointer = second; "
            "if (first.tag != 10U || first.value != 0x10002UL || "
            "first.tail != 3) return 245; "
            "payload = make_payload(0x12345678UL); "
            "if (payload.wide != 0x12345678UL) return 236; "
            "if (consume_payload(payload) != 0x12345678UL) return 243; "
            "payload.low = 0xABCDU; "
            "if (payload.wide != 0x1234ABCDUL) return 237; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_automatic_nested_aggregate_runtime_initializers(self):
        source = (
            "struct Row { int values[3]; "
            "union Number { int signed_value; "
            "unsigned int unsigned_value; } number; int tail; }; "
            "struct Pair { int first; int second; }; "
            "struct Flat { int tag; struct Pair pair; int tail; }; "
            "int calls; "
            "int increment(int value) { calls = calls + 1; "
            "return value + 1; } "
            "int main(void) { int base = 7; "
            "struct Row row = {{base, increment(base)}, {base + 3}, "
            "increment(base + 4)}; "
            "struct Flat flat = {base, increment(base + 1), "
            "base + 2, increment(base + 3)}; "
            "if (row.values[0] != 7 || row.values[1] != 8 || "
            "row.values[2] != 0) return 249; "
            "if (row.number.signed_value != 10 || row.tail != 12) "
            "return 250; "
            "if (flat.tag != 7 || flat.pair.first != 9 || "
            "flat.pair.second != 9 || flat.tail != 11 || calls != 4) "
            "return 251; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_variadic_aggregate_with_hidden_result_pointer(self):
        source = (
            "#include <stdarg.h>\n"
            "struct Record { unsigned long value; int tail; }; "
            "struct Record make_record(unsigned long value, int tail) { "
            "struct Record result; result.value = value; "
            "result.tail = tail; return result; } "
            "struct Record collect_record(unsigned int tag, ...) { "
            "va_list args; struct Record result; "
            "va_start(args, tag); "
            "result = va_arg(args, struct Record); "
            "va_end(args); return result; } "
            "int main(void) { struct Record result; "
            "result = collect_record(9U, make_record(0x12345678UL, -7)); "
            "if (result.value != 0x12345678UL || result.tail != -7) "
            "return 244; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_struct_bitfields_use_lsb_first_target_layout(self):
        source = (
            "struct Flags { unsigned int ready:1; unsigned int code:5; "
            "signed int bias:4; }; "
            "union BitCheck { struct Flags flags; unsigned int raw; }; "
            "union BitCheck initial_bits = { { 1U, 17U, -3 } }; "
            "int main(void) { union BitCheck bits; "
            "if (initial_bits.raw != 0x0363U) return 255; "
            "bits.raw = 0U; "
            "bits.flags.ready = 1U; bits.flags.code = 17U; "
            "bits.flags.bias = -3; "
            "if (bits.flags.ready != 1U || bits.flags.code != 17U || "
            "bits.flags.bias != -3) return 249; "
            "if (bits.raw != 0x0363U) return 252; "
            "bits.flags.code = 31U; "
            "if (bits.flags.ready != 1U || bits.flags.code != 31U || "
            "bits.flags.bias != -3) return 250; "
            "bits.flags.ready = 0U; "
            "if (bits.flags.ready != 0U || bits.flags.code != 31U || "
            "bits.flags.bias != -3) return 251; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_bitfield_zero_width_and_word_boundary_layout(self):
        source = (
            "struct Boundaries { unsigned int before:3; "
            "unsigned int :0; unsigned int after:2; "
            "unsigned int low:15; unsigned int high:1; "
            "unsigned int next:1; }; "
            "union BoundaryCheck { struct Boundaries fields; "
            "unsigned int words[4]; }; "
            "int main(void) { union BoundaryCheck bits; "
            "bits.words[0] = 0U; bits.words[1] = 0U; "
            "bits.words[2] = 0U; bits.words[3] = 0U; "
            "bits.fields.before = 5U; bits.fields.after = 2U; "
            "if (bits.words[0] != 5U || bits.words[1] != 2U) "
            "return 253; "
            "bits.fields.low = 0x7FFFU; bits.fields.high = 1U; "
            "bits.fields.next = 1U; "
            "if (bits.words[2] != 0xFFFFU || bits.words[3] != 1U) "
            "return 254; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_switch_and_goto_control_flow(self):
        source = (
            "int classify(int x) { switch (x) { "
            "case 1: return 11; "
            "case 2: goto found; "
            "case 3: return 33; "
            "default: return 99; } "
            "found: return 22; } "
            "int main(void) { "
            "if (classify(1) != 11) return 101; "
            "if (classify(2) != 22) return 102; "
            "if (classify(3) != 33) return 103; "
            "if (classify(4) != 99) return 104; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_local_function_pointer_calls(self):
        source = (
            "int add_three(int x) { return x + 3; } "
            "int main(void) { int (*fp)(int) = add_three; "
            "if (fp(4) != 7) return 211; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_function_pointer_parameter_call(self):
        source = (
            "int add_three(int value) { return value + 3; } "
            "int invoke(int (*function)(int), int value) "
            "{ return function(value); } "
            "int forward(int (*function)(int), int value) "
            "{ return invoke(function, value); } "
            "int main(void) { "
            "if (invoke(add_three, 9) != 12) return 214; "
            "if (forward(add_three, 10) != 13) return 215; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_invalid_function_pointer_calls_trap(self):
        work = ROOT / "toolchain" / "tests"
        cases = (
            "int main(void) { int (*function)(void) = 0; "
            "return function(); }\n",
            "int main(void) { int (*function)(void); "
            "function = (int (*)(void))0x8001U; "
            "return function(); }\n",
        )
        for index, source_text in enumerate(cases):
            with self.subTest(index=index):
                source = work / f".hackcc_invalid_function_pointer_{index}.c"
                rom = work / f".hackcc_invalid_function_pointer_{index}.hack"
                try:
                    source.write_text(source_text)
                    subprocess.run(
                        [str(DRIVER), str(source), "-o", str(rom)],
                        check=True,
                        capture_output=True,
                        text=True,
                    )
                    result = subprocess.run(
                        [str(EMULATOR), "-n", "10000", str(rom)],
                        capture_output=True,
                        text=True,
                    )
                    self.assertEqual(result.returncode, 0,
                                     result.stdout + result.stderr)
                finally:
                    for path in (source, rom, Path(str(rom) + ".map")):
                        path.unlink(missing_ok=True)

    def test_static_function_pointer_initializer_relocation(self):
        source = (
            "int double_value(int x) { return x + x; } "
            "int (*selected)(int) = double_value; "
            "int main(void) { "
            "if (selected(21) != 42) return 213; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_static_function_pointer_aggregate_member_relocation(self):
        source = (
            "struct Operation { int tag; int (*function)(int); }; "
            "int add_three(int value) { return value + 3; } "
            "static struct Operation operation = {9, add_three}; "
            "int main(void) { "
            "if (operation.tag != 9) return 263; "
            "return operation.function(39); }\n"
        )
        self.assertEqual(self.run_source(source), 42)

    def test_static_function_pointer_array_relocations(self):
        source = (
            "static int increment(int value) { return value + 1; } "
            "static int double_value(int value) { return value + value; } "
            "static int (*operations[2])(int) = { increment, double_value }; "
            "static int call_local(void) { "
            "static int (*selected)(int) = increment; "
            "return selected(6); } "
            "int main(void) { "
            "if (operations[0](4) != 5) return 216; "
            "if (operations[1](4) != 8) return 217; "
            "if (call_local() != 7) return 219; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_static_function_pointer_relocation_to_internal_function(self):
        main_source = (
            "extern int (*selected)(int); "
            "int main(void) { "
            "if (selected(39) != 42) return 218; "
            "return 0; }\n"
        )
        library_source = (
            "static int add_three(int value) { return value + 3; } "
            "int (*selected)(int) = add_three;\n"
        )
        self.assertEqual(self.run_sources([main_source, library_source]), 0)

    def test_function_pointer_integer_encoding_round_trip(self):
        source = (
            "int answer(void) { return 42; } "
            "unsigned int encoded_answer = (unsigned int)answer; "
            "int main(void) { "
            "int (*function)(void) = (int (*)(void))encoded_answer; "
            "unsigned long encoded_wide = (unsigned long)function; "
            "int (*round_trip)(void) = (int (*)(void))encoded_wide; "
            "if ((unsigned int)function != encoded_answer) return 220; "
            "if (encoded_wide != (unsigned long)encoded_answer) return 222; "
            "return round_trip(); }\n"
        )
        self.assertEqual(self.run_source(source), 42)

    def test_void_pointer_null_constant_converts_to_function_pointer(self):
        source = (
            "int (*static_null)(void) = (void *)0; "
            "int main(void) { "
            "int (*local_null)(void) = (void *)0; "
            "if (static_null != 0 || local_null != 0) return 221; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_function_pointer_equality(self):
        source = (
            "int answer(void) { return 42; } "
            "int other(void) { return 17; } "
            "int main(void) { "
            "int (*function)(void) = answer; "
            "if (function != answer || function == other) return 223; "
            "if (answer != function || other == function) return 224; "
            "return function(); }\n"
        )
        self.assertEqual(self.run_source(source), 42)

    def test_include_and_define_driver_options(self):
        work = ROOT / "toolchain" / "tests"
        header = work / "hackcc_probe.h"
        try:
            header.write_text("#define HEADER_VALUE 37\n")
            source = (
                "#include \"hackcc_probe.h\"\n"
                "#ifndef DEFINE_VALUE\n"
                "#error missing define\n"
                "#endif\n"
                "int main(void) { return HEADER_VALUE + DEFINE_VALUE; }\n"
            )
            self.assertEqual(
                self.run_source(
                    source,
                    extra_args=["-I" + str(work), "-DDEFINE_VALUE=4"],
                ),
                41,
            )
        finally:
            header.unlink(missing_ok=True)

    def test_compile_only_object_can_be_relinked(self):
        work = ROOT / "toolchain" / "tests"
        source = work / ".hackcc_object.c"
        obj = work / ".hackcc_object.o"
        rom = work / ".hackcc_object.hack"
        try:
            source.write_text(
                "#ifndef OBJECT_VALUE\n"
                "#error missing define\n"
                "#endif\n"
                "int main(void) { return OBJECT_VALUE; }\n"
            )
            subprocess.run(
                [str(DRIVER), str(source), "-DOBJECT_VALUE=43",
                 "-c", "-o", str(obj)],
                check=True,
                capture_output=True,
                text=True,
            )
            result = subprocess.run(
                [str(DRIVER), str(obj), "-o", str(rom)],
                check=True,
                capture_output=True,
                text=True,
            )
            dump = subprocess.run(
                [str(EMULATOR), "-n", "1000000", "-d", "R13", str(rom)],
                check=True,
                capture_output=True,
                text=True,
            )
            match = re.search(r"RAM\[\s*13\]\s*=\s*(-?\d+)", dump.stdout)
            self.assertIsNotNone(match, dump.stdout)
            self.assertEqual(int(match.group(1)) & 0xFFFF, 43)
        finally:
            for path in (source, obj, rom, Path(str(rom) + ".map")):
                path.unlink(missing_ok=True)

    def test_loop_with_local_updates(self):
        source = (
            "int main(void) { int i = 0; int sum = 0; "
            "while (i < 5) { sum = sum + i; i = i + 1; } "
            "return sum; }\n"
        )
        self.assertEqual(self.run_source(source), 10)

    def test_stack_calls_and_more_than_four_arguments(self):
        source = (
            "int sum6(int a, int b, int c, int d, int e, int f) { "
            "return a+b+c+d+e+f; } "
            "int main(void) { return sum6(1,2,3,4,5,6); }\n"
        )
        self.assertEqual(self.run_source(source), 21)

    def test_recursive_factorial_and_fibonacci(self):
        cases = (
            (
                "int fact(int n) { if (n <= 1) return 1; "
                "return n * fact(n - 1); } "
                "int main(void) { return fact(6); }\n",
                720,
            ),
            (
                "int fib(int n) { if (n <= 1) return n; "
                "return fib(n - 1) + fib(n - 2); } "
                "int main(void) { return fib(10); }\n",
                55,
            ),
        )
        for source, expected in cases:
            with self.subTest(expected=expected):
                self.assertEqual(self.run_source(source), expected)

    def test_local_pointers_arrays_and_pointer_arguments(self):
        source = (
            "int read_value(int *p) { return *p; } "
            "int main(void) { int a[3]; a[0] = 7; int *p = &a[0]; "
            "p[1] = 8; return read_value(p) + a[1]; }\n"
        )
        self.assertEqual(self.run_source(source), 15)

    def test_global_initialized_zeroed_arrays_and_pointer_relocations(self):
        source = (
            "int seed = 7; int zero; int values[3] = {2, 4, 6}; "
            "int *selected = &values[1]; "
            "int main(void) { zero = seed + *selected; return zero; }\n"
        )
        self.assertEqual(self.run_source(source), 11)

    def test_static_pointer_relocation_to_nested_aggregate_member(self):
        source = (
            "struct Pair { int left; int right; }; "
            "static struct Pair rows[2] = {{1, 2}, {3, 4}}; "
            "static int *selected = &rows[1].right; "
            "int main(void) { return *selected; }\n"
        )
        self.assertEqual(self.run_source(source), 4)

    def test_external_nested_aggregate_member_relocation(self):
        main_source = (
            "extern int *selected; "
            "int main(void) { return *selected; }\n"
        )
        library_source = (
            "struct Pair { int left; int right; }; "
            "struct Pair rows[2] = {{1, 2}, {3, 4}}; "
            "int *selected = &rows[1].right;\n"
        )
        self.assertEqual(self.run_sources([main_source, library_source]), 4)

    def test_data_pointer_relocation_to_external_global(self):
        main_source = (
            "extern int shared; extern int *selected; "
            "int main(void) { return *selected; }\n"
        )
        library_source = (
            "int shared = 73; int *selected = &shared;\n"
        )
        self.assertEqual(self.run_sources([main_source, library_source]), 73)

    def test_external_array_pointer_relocation_addend(self):
        main_source = (
            "extern int values[4]; extern int *middle; extern int *end; "
            "int main(void) { "
            "if (middle != values + 2) return 256; "
            "if (end != values + 4) return 261; "
            "if (middle - values != 2 || end - values != 4) return 262; "
            "return *middle; }\n"
        )
        library_source = (
            "int values[4] = {3, 5, 7, 9}; "
            "int *middle = values + 2; int *end = values + 4;\n"
        )
        self.assertEqual(self.run_sources([main_source, library_source]), 7)

    def test_uninitialized_global_and_16_bit_overflow(self):
        source = (
            "int uninitialized; "
            "int main(void) { int x = 32767; uninitialized = x + 1; "
            "return uninitialized + uninitialized; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_repeated_calls_reuse_frame_without_data_collision(self):
        source = (
            "int bump(int n) { return n + 3; } "
            "int main(void) { int i = 0; int sum = 0; "
            "while (i < 20) { sum = bump(sum); i = i + 1; } "
            "return sum; }\n"
        )
        self.assertEqual(self.run_source(source), 60)

    def test_larger_multi_file_program(self):
        main_source = (
            "int add(int a, int b); int mul(int a, int b); "
            "int main(void) { int i = 0; int sum = 0; "
            "while (i < 5) { sum = sum + add(i, 1) + mul(i, 2); i = i + 1; } "
            "return sum; }\n"
        )
        helper_source = (
            "int add(int a, int b) { return a + b; } "
            "int mul(int a, int b) { return a * b; }\n"
        )
        self.assertEqual(self.run_sources([main_source, helper_source]), 35)

    def test_static_ram_collision_is_rejected(self):
        work = ROOT / "toolchain" / "tests"
        source = work / ".hackcc_collision.asm"
        rom = work / ".hackcc_collision.hack"
        try:
            source.write_text(
                ".var collision 16369\n"
                "(main)\n"
                "@collision\n0;JMP\n"
            )
            result = subprocess.run(
                [str(ROOT / "scripts" / "hackasm.py"), "asm", str(source),
                 "-o", str(rom)],
                capture_output=True,
                text=True,
            )
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("reserved for MMIO", result.stderr)
        finally:
            source.unlink(missing_ok=True)
            rom.unlink(missing_ok=True)

    def test_static_data_sets_initial_stack_pointer(self):
        source = (
            "extern unsigned int __hack_sp; static int values[300]; "
            "int main(void) { "
            "if (__hack_sp < 316U) return 274; "
            "values[299] = 47; return values[299] - 47; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_static_data_stack_reserve_is_checked(self):
        work = ROOT / "toolchain" / "tests"
        source = work / ".hackcc_stack_reserve.c"
        rom = work / ".hackcc_stack_reserve.hack"
        try:
            source.write_text(
                "static int values[16129]; "
                "int main(void) { return 0; }\n"
            )
            result = subprocess.run(
                [str(DRIVER), str(source), "-o", str(rom)],
                capture_output=True,
                text=True,
            )
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("leaves less than 256 words for stack", result.stderr)
        finally:
            for path in (source, rom, Path(str(rom) + ".map")):
                path.unlink(missing_ok=True)

    def test_string_and_character_array_initialization(self):
        source = (
            "char msg[] = \"OK\"; "
            "int main(void) { return msg[1]; }\n"
        )
        self.assertEqual(self.run_source(source), 75)

    def test_automatic_string_array_initialization(self):
        source = (
            "int main(void) { char inferred[] = \"OK\"; "
            "char padded[4] = \"Hi\"; "
            "if (inferred[0] != 'O' || inferred[1] != 'K' || "
            "inferred[2] != 0) return 252; "
            "if (padded[0] != 'H' || padded[1] != 'i' || "
            "padded[2] != 0 || padded[3] != 0) return 253; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_static_initialized_array_and_zeroed_element(self):
        source = (
            "static int values[4] = {10, 20, 30}; "
            "int main(void) { return values[0] + values[1] "
            "+ values[2] + values[3]; }\n"
        )
        self.assertEqual(self.run_source(source), 60)

    def test_static_struct_and_union_initializers(self):
        source = (
            "struct Pair { int left; int right; }; "
            "union Number { int signed_value; unsigned int unsigned_value; }; "
            "static struct Pair pair = {12, 30}; "
            "static union Number number = {15}; "
            "int main(void) { "
            "if (pair.left != 12 || pair.right != 30) return 241; "
            "if (number.signed_value != 15) return 242; "
            "number.unsigned_value = 65535U; "
            "if (number.unsigned_value != 65535U) return 243; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_static_aggregate_pointer_member_relocation(self):
        source = (
            "struct Holder { int tag; int *selected; }; "
            "static int values[3] = {5, 7, 9}; "
            "static struct Holder holder = {10, &values[1]}; "
            "int main(void) { "
            "if (holder.tag != 10) return 259; "
            "if (*holder.selected != 7) return 260; "
            "*holder.selected = 11; return values[1]; }\n"
        )
        self.assertEqual(self.run_source(source), 11)

    def test_nested_static_aggregate_and_partial_initializers(self):
        source = (
            "struct Row { int values[3]; int total; }; "
            "static struct Row rows[2] = "
            "{{ {2, 4, 6}, 12 }, { {1}, 1 }}; "
            "int main(void) { "
            "if (rows[0].values[0] != 2 || rows[0].values[1] != 4 "
            "|| rows[0].values[2] != 6 || rows[0].total != 12) "
            "return 244; "
            "if (rows[1].values[0] != 1 || rows[1].values[1] != 0 "
            "|| rows[1].values[2] != 0 || rows[1].total != 1) "
            "return 245; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_static_pointer_relocation(self):
        source = (
            "static int value = 23; static int *selected = &value; "
            "int main(void) { return *selected; }\n"
        )
        self.assertEqual(self.run_source(source), 23)

    def test_static_pointer_relocation_addends(self):
        source = (
            "static unsigned int values[4] = {3U, 5U, 7U, 9U}; "
            "static unsigned int *middle = values + 2; "
            "static unsigned int *last = &values[3]; "
            "static unsigned int *first = &values[0]; "
            "int main(void) { "
            "return (int)(*middle + *last + *(first + 1)); }\n"
        )
        self.assertEqual(self.run_source(source), 21)

    def test_static_string_pointer_relocation(self):
        source = (
            "static char *message = \"OK\"; "
            "static char *other = \"C\"; "
            "int main(void) { "
            "if (message[0] != 'O' || message[1] != 'K' || "
            "message[2] != 0) return 254; "
            "if (other[0] != 'C' || other[1] != 0) return 255; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_static_local_storage_persists_across_calls(self):
        source = (
            "int next(void) { static int value = 4; value = value + 1; "
            "return value; } "
            "int main(void) { return next() + next(); }\n"
        )
        self.assertEqual(self.run_source(source), 11)

    def test_runtime_memcpy_is_linked_when_referenced(self):
        source = (
            "#include <libhack.h>\n"
            "int main(void) { unsigned int source[3] = {10, 20, 30}; "
            "unsigned int destination[3] = {0, 0, 0}; "
            "void *result = memcpy(destination, source, 3U); "
            "if (result != destination) return 264; "
            "if (destination[0] != 10U || destination[1] != 20U || "
            "destination[2] != 30U) return 265; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_stddef_header_types_and_offsetof(self):
        source = (
            "#include <stddef.h>\n"
            "struct Layout { char first; int second; }; "
            "int main(void) { size_t size = 3U; ptrdiff_t difference = -1; "
            "wchar_t wide = 65U; "
            "if (size != 3U || difference != -1 || wide != 65U) "
            "return 279; "
            "if (offsetof(struct Layout, second) != 1U) return 280; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_unused_runtime_helper_is_not_linked(self):
        work = ROOT / "toolchain" / "tests"
        source = work / f".hackcc_{self._testMethodName}.c"
        rom = work / f".hackcc_{self._testMethodName}.hack"
        try:
            source.write_text("int main(void) { return 42; }\n")
            subprocess.run(
                [str(DRIVER), str(source), "-o", str(rom)],
                check=True,
                capture_output=True,
                text=True,
            )
            map_text = Path(str(rom) + ".map").read_text()
            for name in (
                "memcpy", "memset", "strlen", "strcmp", "malloc", "free",
                "hack_getkey", "hack_screen_clear", "hack_putc",
            ):
                self.assertNotRegex(map_text, rf"(?m)^label {name} ")
        finally:
            for path in (source, rom, Path(str(rom) + ".map")):
                path.unlink(missing_ok=True)

    def test_runtime_allocator_reuses_blocks_and_honors_stack_guard(self):
        source = (
            "#include <libhack.h>\n"
            "int main(void) { unsigned int *first; unsigned int *second; "
            "unsigned int *reused; "
            "if (malloc(0U) != (void *)0) return 275; "
            "first = (unsigned int *)malloc(2U); "
            "second = (unsigned int *)malloc(1U); "
            "if (!first || !second || first == second) return 276; "
            "first[0] = 123U; first[1] = 456U; "
            "second[0] = 789U; "
            "free(first); reused = (unsigned int *)malloc(2U); "
            "if (reused != first || second[0] != 789U) return 277; "
            "free(second); free(reused); free((void *)0); "
            "if (malloc(16000U) != (void *)0) return 278; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source), 0)

    def test_runtime_allocator_gives_freed_room_back_to_the_stack(self):
        source = (
            "#include <libhack.h>\n"
            "unsigned int *allocate_deep(unsigned int depth) { "
            "volatile unsigned int padding[128]; unsigned int index; "
            "for (index = 0; index < 128U; ++index) "
            "padding[index] = depth + index; "
            "if (depth == 0U) return (unsigned int *)malloc(1U); "
            "return allocate_deep(depth - 1U); } "
            "int main(void) { void *block; unsigned int *deep; "
            "block = malloc(15000U); if (!block) return 296; "
            "free(block); deep = allocate_deep(20U); "
            "if ((unsigned int)deep != 16383U) return 297; "
            "if (malloc(1U) == (void *)0) return 298; "
            "return 0; }\n"
        )
        self.assertEqual(self.run_source(source, max_cycles=3000000), 0)

    def test_runtime_string_helpers_are_selected_on_demand(self):
        work = ROOT / "toolchain" / "tests"
        source = work / f".hackcc_{self._testMethodName}.c"
        rom = work / f".hackcc_{self._testMethodName}.hack"
        source.write_text(
            "#include <libhack.h>\n"
            "int main(void) { unsigned int values[3]; "
            "char high[2] = {-1, 0}; char low[2] = {1, 0}; "
            "if (memset(values, 0x1234, 3U) != values) return 266; "
            "if (values[0] != 0x1234U || values[2] != 0x1234U) "
            "return 267; "
            "if (strlen(\"Hack\") != 4U) return 268; "
            "if (strlen(\"\") != 0U) return 272; "
            "if (strcmp(\"Hack\", \"Hack\") != 0) return 269; "
            "if (strcmp(\"A\", \"B\") >= 0) return 270; "
            "if (strcmp(\"A\", \"AB\") >= 0) return 273; "
            "if (strcmp(high, low) <= 0) return 271; "
            "return 0; }\n"
        )
        try:
            subprocess.run(
                # -O0: the optimizer folds strlen("literal") away.
                [str(DRIVER), "-O0", str(source), "-o", str(rom)],
                check=True,
                capture_output=True,
                text=True,
            )
            map_text = Path(str(rom) + ".map").read_text()
            for name in ("memset", "strlen", "strcmp"):
                self.assertRegex(map_text, rf"(?m)^label {name} ")
            self.assertNotRegex(map_text, r"(?m)^label memcpy ")
            result = subprocess.run(
                [str(EMULATOR), "-n", "1000000", "-d", "R13", str(rom)],
                check=True,
                capture_output=True,
                text=True,
            )
            match = re.search(r"RAM\[\s*13\]\s*=\s*(-?\d+)", result.stdout)
            self.assertIsNotNone(match, result.stdout)
            self.assertEqual(int(match.group(1)) & 0xFFFF, 0)
        finally:
            for path in (source, rom, Path(str(rom) + ".map")):
                path.unlink(missing_ok=True)

    def test_runtime_mmio_helpers_are_selected_on_demand(self):
        work = ROOT / "toolchain" / "tests"
        source = work / f".hackcc_{self._testMethodName}.c"
        rom = work / f".hackcc_{self._testMethodName}.hack"
        source.write_text(
            "#include <hack.h>\n"
            "int main(void) { "
            "volatile unsigned int *screen = HACK_SCREEN; "
            "screen[0] = 123U; screen[4096] = 789U; "
            "screen[8191] = 456U; "
            "hack_screen_clear(); "
            "if (screen[0] != 0U || screen[4096] != 0U || "
            "screen[8191] != 0U) return 281; "
            "return hack_getkey(); }\n"
        )
        try:
            subprocess.run(
                [str(DRIVER), str(source), "-o", str(rom)],
                check=True,
                capture_output=True,
                text=True,
            )
            map_text = Path(str(rom) + ".map").read_text()
            for name in ("hack_getkey", "hack_screen_clear", "hack_putc"):
                self.assertRegex(map_text, rf"(?m)^label {name} ")
            self.assertNotRegex(map_text, r"(?m)^label memcpy ")
            for key, expected in ((["-k", "65"], 65), ([], 0)):
                result = subprocess.run(
                    [str(EMULATOR), "-n", "3000000", *key, "-d", "R13",
                     str(rom)],
                    check=True,
                    capture_output=True,
                    text=True,
                )
                match = re.search(
                    r"RAM\[\s*13\]\s*=\s*(-?\d+)", result.stdout
                )
                self.assertIsNotNone(match, result.stdout)
                self.assertEqual(int(match.group(1)) & 0xFFFF, expected)
        finally:
            for path in (source, rom, Path(str(rom) + ".map")):
                path.unlink(missing_ok=True)

    def test_runtime_console_glyph_controls_wrapping_and_scrolling(self):
        work = ROOT / "toolchain" / "tests"
        source = work / f".hackcc_{self._testMethodName}.c"
        rom = work / f".hackcc_{self._testMethodName}.hack"
        source.write_text(
            "#include <hack.h>\n"
            "int main(void) { unsigned int index; "
            "volatile unsigned int *screen = HACK_SCREEN; "
            "hack_screen_clear(); hack_putc('A'); "
            "if (screen[0] != 28U) return 282; "
            "hack_putc('\\b'); "
            "if (screen[0] != 0U) return 283; "
            "screen[0] = 123U; hack_putc('\\b'); "
            "if (screen[0] != 123U) return 284; "
            "hack_putc(0); hack_putc(127); "
            "if (screen[0] != 123U) return 292; "
            "hack_screen_clear(); hack_putc('A'); hack_putc('B'); "
            "if (screen[0] != 0x1e1cU) return 293; "
            "hack_screen_clear(); "
            "hack_putc('\\t'); hack_putc('A'); "
            "if (screen[4] != 28U) return 285; "
            "hack_putc('\\r'); hack_putc('\\n'); hack_putc('B'); "
            "if (screen[256] != 30U) return 286; "
            "hack_screen_clear(); "
            "for (index = 0; index < 63U; ++index) hack_putc(' '); "
            "hack_putc('A'); "
            "if (screen[31] != 0x1c00U) return 287; "
            "hack_putc('B'); "
            "if (screen[256] != 30U) return 288; "
            "hack_screen_clear(); "
            "if (screen[0] != 0U || screen[256] != 0U) "
            "return 289; "
            "hack_putc(-1); "
            "if (screen[64] != 32U) return 290; "
            "hack_screen_clear(); hack_putc(128); "
            "if (screen[64] != 32U) return 294; "
            "hack_screen_clear(); hack_putc('~'); "
            "if (screen[64] != 36U) return 295; "
            "hack_screen_clear(); screen[256] = 0x1234U; "
            "for (index = 0; index < 32U; ++index) hack_putc('\\n'); "
            "if (screen[0] != 0x1234U || "
            "screen[8191] != 0U) return 291; "
            "return 0; }\n"
        )
        try:
            subprocess.run(
                [str(DRIVER), str(source), "-o", str(rom)],
                check=True,
                capture_output=True,
                text=True,
            )
            result = subprocess.run(
                [str(EMULATOR), "-n", "20000000", "-d", "R13", str(rom)],
                check=False,
                capture_output=True,
                text=True,
            )
            self.assertEqual(
                result.returncode, 0,
                result.stdout + result.stderr,
            )
            match = re.search(r"RAM\[\s*13\]\s*=\s*(-?\d+)", result.stdout)
            self.assertIsNotNone(match, result.stdout)
            self.assertEqual(int(match.group(1)) & 0xFFFF, 0)
        finally:
            for path in (source, rom, Path(str(rom) + ".map")):
                path.unlink(missing_ok=True)

    def test_multi_file_linking_with_external_global_and_static_names(self):
        main_source = (
            "extern int shared; int helper(void); "
            "static int value = 3; "
            "int main(void) { return shared + helper() + value; }\n"
        )
        helper_source = (
            "int shared = 20; static int value = 7; "
            "int helper(void) { return shared + value; }\n"
        )
        self.assertEqual(self.run_sources([main_source, helper_source]), 50)

    def test_unresolved_external_is_rejected(self):
        source = ROOT / "toolchain" / "tests" / ".hackcc_missing.c"
        rom = ROOT / "toolchain" / "tests" / ".hackcc_missing.hack"
        try:
            source.write_text(
                "int missing(void); "
                "int main(void) { return missing(); }\n"
            )
            result = subprocess.run(
                [str(DRIVER), str(source), "-o", str(rom)],
                capture_output=True,
                text=True,
            )
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("unresolved symbol 'missing'", result.stderr)
        finally:
            for path in (source, rom, Path(str(rom) + ".map")):
                path.unlink(missing_ok=True)

    def check_all_levels(self, source, expected):
        for level in ("-O0", "-O1", "-O2", "-Os"):
            with self.subTest(level=level):
                self.assertEqual(
                    self.run_source(source, extra_args=[level]),
                    expected & 0xFFFF,
                )

    def test_constant_index_dereferences_pointer_elements(self):
        self.check_all_levels(
            "struct s { int a, b; } s1 = {3, 4}; "
            "struct s *t[2] = {0, &s1}; char *n[] = {\"ab\", \"cd\"}; "
            "int main(void) { int x = 5, y = 7; int *a[3]; "
            "a[2] = &y; a[1] = &x; *a[1] = 6; "
            "if (*a[2] != 7 || x != 6) return 1; "
            "if (t[1]->a != 3 || t[1]->b != 4) return 2; "
            "if (n[1][0] != 'c' || n[1][1] != 'd') return 3; "
            "return 0; }\n", 0)

    def test_constant_address_access(self):
        self.check_all_levels(
            "int main(void) { int i; *(int *)0x4000 = 77; "
            "for (i = 1; i < 5; i++) ((int *)16384)[i] = i; "
            "return *(volatile int *)16384 + ((int *)16384)[4]; }\n", 81)

    def test_division_edge_cases(self):
        self.check_all_levels(
            "int sd(int a, int b) { return a / b; } "
            "int sm(int a, int b) { return a % b; } "
            "unsigned ud(unsigned a, unsigned b) { return a / b; } "
            "unsigned um(unsigned a, unsigned b) { return a % b; } "
            "unsigned n(unsigned long a, unsigned b) "
            "{ return (unsigned)((~a) / (b | 1U)); } "
            "int main(void) { int m = -32767 - 1; "
            "if (sd(m, 3) != -10922 || sm(m, 1000) != -768) return 1; "
            "if (sd(m, m) != 1 || sd(5, m) != 0 || sm(5, m) != 5) return 2; "
            "if (ud(65535U, 1U) != 65535U || um(65535U, 7U) != 1U) return 3; "
            "if (ud(65535U, 32768U) != 1U || ud(3U, 65535U) != 0U) return 4; "
            "if (n(2855932372UL, 6U) != 55521U) return 5; "
            "return 0; }\n", 0)

    def test_same_named_block_statics_and_predefined_names(self):
        self.check_all_levels(
            "int SP = 5; int R7 = 6; int SCREEN = 7; "
            "int f(void) { static int n; return ++n; } "
            "int g(void) { static int n = 10; return ++n; } "
            "int main(void) { f(); g(); "
            "return f() * 100 + g() + SP + R7 + SCREEN; }\n", 230)

    def test_loop_body_ending_in_conditional_continue(self):
        # Once crashed the front end (use after free in for_statement).
        self.check_all_levels(
            "int g; int main(void) { int i; for (i = 0; i < 9; i++) { "
            "int j; for (j = 0; j < 3; j++) { g += j; if (g & i) continue; } "
            "if (g > 100) continue; } return g; }\n", 27)

    def test_simplified_expressions_keep_their_type(self):
        # Once rewritten were a+0, a*1, 0-a and a*-1 without converting a first.
        self.check_all_levels(
            "int v = -1, m = -32767 - 1; unsigned u = 1; long r; "
            "int main(void) { "
            "r = (long)(v + 0U); if (r != 65535L) return 1; "
            "r = (long)(v * 1U); if (r != 65535L) return 2; "
            "r = 0L - u; if (r != -1L) return 3; "
            "r = m * -1L; if (r != 32768L) return 4; "
            "r = m / -1L; if (r != 32768L) return 5; "
            "if (sizeof(v + 0L) != 2) return 6; "
            "v += 0L; if (v != -1) return 7; "
            "return 0; }\n", 0)

    def test_helpers_keep_their_first_argument(self):
        # The shift count needs a helper, too.
        self.check_all_levels(
            "unsigned u = 0xe6de; long l = 65536; int n = 5; "
            "long f(void) { return (long)u << ((n >> 2) + 1); } "
            "int main(void) { "
            "if ((((unsigned long)u >> (((int)l >> 14) & 31)) & 3) != 2) "
            "return 1; return f() == 0x39b78L ? 0 : 2; }\n", 0)

    def test_long_plus_large_constant(self):
        self.check_all_levels(
            "unsigned long z = 5; int main(void) { "
            "if (z + 3732501917UL != 3732501922UL) return 1; "
            "if (z - 3732501917UL != 562465384UL) return 2; "
            "if (z + 32768UL != 32773UL) return 3; "
            "if ((long)z - 32768L != -32763L) return 4; return 0; }\n", 0)

    def test_parameter_and_its_changed_copy(self):
        self.check_all_levels(
            "long f(unsigned long p, volatile int q) { "
            "unsigned long v = 5 + p; int w = q + 1; w += 2; "
            "return v * 100 + p * 10 + q + w; } "
            "int main(void) { return (int)f(3, 1); }\n", 835)

    def test_float_constants_are_folded_as_float(self):
        self.check_all_levels(
            "float a = 0.1F, b = 3.0F; int main(void) { "
            "float c = a * b, d = a / b; "
            "if (c != 0.1F * 3.0F || d != 0.1F / 3.0F) return 1; "
            "if ((double)(0.1F * 3.0F) != (double)c) return 2; "
            "return 0; }\n", 0)

    def test_operand_at_a_computed_floating_index(self):
        # The address of an operand needs the floating accumulators.
        for kind in ("float", "double"):
            self.check_all_levels(
                f"{kind} v[4] = {{1, 2, 4, 8}}, *p[4] = {{v, v+1, v+2, v+3}}, "
                "i = 2.0; long n = 9; int main(void) { "
                "if (n - *p[(int)i & 3] != 5) return 1; "
                "if (*p[(int)(i + 1)] - *p[(int)i & 3] != 4) return 2; "
                "if (n < v[(int)(i * i) & 3]) return 3; "
                "if (*p[(int)i] / v[(int)(i - 1)] != 2) return 4; "
                "v[(int)i] += v[(int)(i + 1)]; if (v[2] != 12) return 5; "
                "*p[(int)i] = v[(int)i - 1]; return (int)v[2] - 2; }\n", 0)

    def test_known_long_shifted_by_one(self):
        self.check_all_levels(
            "long f(long a) { int v = 15; "
            "return ((unsigned long)v << 1) ^ a; } "
            "int main(void) { return f(-3) == -29L ? 0 : 1; }\n", 0)

    def test_random_allocations(self):
        # Contents survive, everything merges again, and memory is reused.
        source = """
#include <libhack.h>
#define N 24
static unsigned int *at[N]; static unsigned int size[N]; static unsigned int seed = 7;
static unsigned int next(void) { return seed = seed * 25173U + 13849U; }
static int check(int i)
{
	unsigned int k;
	for (k = 0; k < size[i]; k++)
		if (at[i][k] != i * 256 + k) return 1;
	return 0;
}
int main(void)
{
	int step, i; unsigned int k; void *all;
	for (step = 0; step < 500; step++) {
		i = (next() >> 4) % N;
		if (at[i]) {
			if (check(i)) return 1;
			free(at[i]); at[i] = 0;
			continue;
		}
		size[i] = (next() >> 5) % 60 + 1;
		if (!(at[i] = malloc(size[i]))) return 2;
		if ((unsigned int)at[i] + size[i] > 16384U) return 3;
		/* some 24 blocks of 61 words, if holes are used again */
		if ((unsigned int)at[i] < 16384U - 3000U) return 4;
		for (k = 0; k < size[i]; k++) at[i][k] = i * 256 + k;
	}
	for (i = 0; i < N; i++) { if (at[i] && check(i)) return 5; free(at[i]); }
	if (!(all = malloc(15000U))) return 6;
	free(all);
	at[0] = malloc(10U); at[1] = malloc(10U); at[2] = malloc(10U);
	free(at[0]); all = malloc(4U); at[3] = malloc(5U);
	if (malloc(65535U) || malloc(16000U)) return 7;
	/* 10 words hold blocks of 4 and 5 */
	return (all == at[0] + 6 && at[3] == at[0]) ? 0 : 8;
}
"""
        for level in ("-O0", "-O1", "-Os"):
            with self.subTest(level=level):
                self.assertEqual(self.run_source(
                    source, max_cycles=9000000, extra_args=[level]), 0)

    def test_objects_and_duplicate_definitions(self):
        driver = str(ROOT / "scripts" / "hack-cc")
        with tempfile.TemporaryDirectory() as work:
            def run(*arguments):
                return subprocess.run([driver, *arguments], cwd=work,
                                      capture_output=True, text=True)
            Path(work, "a.c").write_text(
                "int f(int); int main(void) { return f(2); }\n")
            Path(work, "b.c").write_text(
                "static int k = 20; int f(int x) { return x * k; }\n")
            self.assertEqual(run("-c", "a.c", "b.c").returncode, 0)
            self.assertEqual(run("a.o", "b.o", "-o", "p.hack").returncode, 0)
            result = subprocess.run(
                [str(EMULATOR), "-d", "R13", str(Path(work, "p.hack"))],
                capture_output=True, text=True)
            self.assertRegex(result.stdout, r"= +40\b")
            self.assertIn("'f' is defined in both b.o and b.c",
                          run("a.o", "b.o", "b.c", "-o", "p.hack").stderr)

    def test_all_output_formats(self):
        """Without a suffix every format; .asm is what the web IDE accepts."""
        driver = str(ROOT / "scripts" / "hack-cc")
        suffixes = {".hack", ".hack.map", ".asm", ".elf", ".hex", ".bin", ".mem"}
        dest = "(A|M|D|AM|AD|MD|AMD)="
        comp = ("0|1|-1|D|[!-]?[AM]|[!-]D|[DAM][+-]1|D[-+&|][AM]|[AM]-D")
        syntax = re.compile(
            r"(@\d+|@[A-Za-z_.$:][\w.$:]*|\([A-Za-z_.$:][\w.$:]*\)"
            rf"|({dest})?({comp})(;J(GT|EQ|GE|LT|NE|LE|MP))?)?")
        with tempfile.TemporaryDirectory() as work:
            def run(*arguments):
                return subprocess.run([driver, *arguments], cwd=work,
                                      capture_output=True, text=True)
            source = Path(work, "p.c")
            source.write_text(
                "int a[5] = {1, 2, 3}; static long s; double d = 1.5;\n"
                "int main(void) { int i; for (i = 0; i < 5; i++)\n"
                "s += a[i] * i; d *= s; a[4] = d; return a[4]; }\n")
            for level in ("-O0", "-O1", "-Os"):
                result = run(level, "p.c")
                self.assertEqual((result.returncode, result.stderr), (0, ""))
                self.assertEqual({p.name for p in Path(work).iterdir()},
                                 {"p" + s for s in suffixes} | {"p.c"})
                lines = [line.split("//")[0].strip() for line in
                         Path(work, "p.asm").read_text().splitlines()]
                for line in lines:
                    self.assertTrue(syntax.fullmatch(line), line)
                labels = {x[1:-1] for x in lines if x.startswith("(")}
                for line in lines:
                    if line.startswith("@") and not line[1:].isdigit():
                        self.assertIn(line[1:], labels | {"SP", "LCL"})
                again = subprocess.run(
                    [str(ROOT / "scripts" / "hackasm.py"), "asm", "p.asm"],
                    cwd=work, capture_output=True, text=True, check=True)
                self.assertEqual(again.stdout, Path(work, "p.hack").read_text())
                for name in ("p.hack", "p.elf", "p.hex", "p.bin"):
                    result = subprocess.run(
                        [str(EMULATOR), "-d", "R13", str(Path(work, name))],
                        capture_output=True, text=True)
                    self.assertRegex(result.stdout, r"= +12\b")
            self.assertEqual(run("p.c", "-o", "q").returncode, 0)
            self.assertEqual({p.name[1:] for p in Path(work).glob("q*")}, suffixes)
            self.assertEqual(run("p.c", "-o", "r.asm").returncode, 0)
            self.assertEqual([p.name for p in Path(work).glob("r*")], ["r.asm"])
            self.assertEqual(run("p.c", "-o", "t.out").returncode, 0)
            self.assertEqual({p.name for p in Path(work).glob("t*")},
                             {"t.out", "t.out.map"})
            Path(work, "p.asm").write_text("@1\n")
            self.assertIn("not made by hack-cc", run("p.c").stderr)
            self.assertEqual(Path(work, "p.asm").read_text(), "@1\n")

    def test_branches_that_end_with_similar_calls(self):
        # The common end of the branches begins between the arguments; the code
        # after the first branch must still find x on the stack.
        self.check_all_levels(
            "int sum, paddle[2]; "
            "void rect(int x, int y, int w, int h, int how) "
            "{ sum = sum * 3 + x + y + w * h + how; } "
            "void move(int side, int by) { int x, y, old; "
            "old = paddle[side]; y = old + by; if (y < 4) y = 4; "
            "if (y > 212) y = 212; x = side ? 480 : 24; "
            "if (y > old) { rect(x, old, 8, y - old, 2); "
            "rect(x, old + 40, 8, y - old, 2); } "
            "else if (y < old) { rect(x, y, 8, old - y, 2); "
            "rect(x, y + 40, 8, old - y, 2); } paddle[side] = y; } "
            "int main(void) { paddle[0] = 100; paddle[1] = 108; "
            "move(1, 3); move(0, -3); return sum; }\n", 23092)

    def test_inline_functions(self):
        # They are compiled when the parser is elsewhere already.
        self.check_all_levels(
            "static inline int up(int a); "
            "static inline void fill(int *p) "
            "{ int i; for (i = 0; i < 3; i++) p[i] = up(i); } "
            "static inline long wide(long a, int b) "
            "{ long c[3]; c[1] = a * b; return c[1] + b; } "
            "inline int plain(int a) { return a - 1; } "
            "static inline int up(int a) { return a + 1; } "
            "static inline int unused(int a) { return a; } "
            "static inline int twice(int a) { return a * 2; } "
            "int v[3]; int (*pointer)(int); "
            "int main(void) { fill(v); return v[2] * 100 + plain(3) * 10 + "
            "(int)(wide(70000L, 3) >> 16) + pointer(2); } "
            "int (*pointer)(int) = twice;\n", 327)

    def test_switch_in_inline_functions(self):
        for always in ("", "__attribute__((always_inline)) "):
            self.check_all_levels(
                "int other(int x) { return x ? x : 3; } "
                "static inline " + always + "int f(int a) { int r = 0; "
                "switch (a) { case 1: r = 5; break; case 2: r = 7; "
                "case 3: r++; break; case 9: r = 20; break; default: r = a; } "
                "return r; } int more(int a) { if (a) return a; return 2; } "
                "int main(void) { return f(1) + f(2) * 10 + f(3) * 100 + "
                "f(4) * 1000 + f(9); }\n", 4205)

    def test_arguments_of_main_are_zero(self):
        self.check_all_levels(
            "int v[400]; int main(int argc, char **argv) { int i; "
            "for (i = 0; i < 400; i++) v[i] = i + 1; "
            "return argc == 0 && argv == 0 ? v[7] : 1; }\n", 8)

    def test_floating_type_sizes(self):
        self.check_all_levels(
            "int main(void) { return sizeof(float) * 100 + "
            "sizeof(double) * 10 + sizeof(long double); }\n", 244)

    def test_generated_code_stays_compact(self):
        work = ROOT / "toolchain" / "tests"
        source = work / ".hackcc_compact.c"
        rom = work / ".hackcc_compact.hack"
        try:
            source.write_text(
                "char f[2000]; int main(void) { int i, j, n = 0; "
                "for (i = 2; i < 2000; i++) f[i] = 1; "
                "for (i = 2; i < 2000; i++) if (f[i]) { n++; "
                "for (j = i + i; j < 2000; j += i) f[j] = 0; } return n; }\n"
            )
            subprocess.run([str(DRIVER), str(source), "-o", str(rom)],
                           check=True, capture_output=True, text=True)
            self.assertLess(len(rom.read_text().split()), 200)
        finally:
            for path in (source, rom, Path(str(rom) + ".map")):
                path.unlink(missing_ok=True)


if __name__ == "__main__":
    unittest.main()
