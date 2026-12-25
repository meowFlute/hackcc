# hackcc specifications

These documents describe the Hack C target: strict ANSI C89 / ISO/IEC 9899:1990,
freestanding, with a supplemental, non-hosted `libhack`. To work on the compiler, start
with [AGENTS.md](../../AGENTS.md).

## Documents

- [Hack C89 ABI](hack-c89-abi.md) — memory map, types, representation, calling
  convention, startup, and linker rules.
- [`libhack` API](libhack-api.md) — the supplemental memory, allocation,
  screen, keyboard, and console interfaces.
- [C89 conformance profile](c89-conformance.md) — required language/library
  scope, implementation-defined choices, headers, limits, and conformance
  evidence.
- [Implementation status](implementation-status.md) — what works, known gaps, how
  the compiler and its tests are organized.

## Normative language

**MUST**, **SHOULD** and **MAY** state requirements for the implementation and for code
that is linked with its output. They are implemented unless the implementation status
says otherwise.
