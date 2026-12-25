# hackcc specifications

These documents describe the Hack C target: strict ANSI C89 / ISO/IEC 9899:1990,
freestanding, with a supplemental, non-hosted `libhack`. The compiler implements
it apart from the deviations listed in the
[implementation status](implementation-status.md).

## Documents

- [Hack C89 ABI](hack-c89-abi.md) — memory map, types, representation, calling
  convention, startup, and linker rules.
- [`libhack` API](libhack-api.md) — the supplemental memory, allocation,
  screen, keyboard, and console interfaces.
- [C89 conformance profile](c89-conformance.md) — required language/library
  scope, implementation-defined choices, headers, limits, and conformance
  evidence.
- [Implementation status and roadmap](implementation-status.md) — current
  verified subset, known gaps, and the next engineering work.

## Normative language

The terms **MUST**, **MUST NOT**, **SHOULD**, and **MAY** describe the target
specification. Unless a section says otherwise, a requirement is prospective
and may not yet be implemented.

## Revision state

Version 0.1 records the design choices confirmed during the ABI review on
2026-11-29, including ignoring DEL (`0x7f`) in `hack_putc`. No unresolved
normative ABI or API choices are currently listed; implementation gaps remain
tracked separately in [implementation status](implementation-status.md).
