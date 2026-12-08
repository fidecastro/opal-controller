# 06 — The `nop` serialization format

Per-node properties travel as binary blobs encoded with the `nop`
library (libnop). Decoding them is the master key to the firmware's
structures: **the device's own serialized blobs are the authoritative
structural reference** — more reliable than any documentation, because
they are the bytes the running code actually consumes.

## Envelope grammar

Every value is a single prefix byte (low 5 bits = type tag, high bits =
trailing padding), then a payload:

| Byte (tag) | Type | Payload |
|------------|------|---------|
| `0x00`–`0x7E` | positive fixint | the value itself |
| `0x01` / `0x00` | boolean true / false | — |
| `0x80` `81` `82` `83` | u8 / u16 / u32 / u64 | 1/2/4/8 bytes LE |
| `0x84`–`0x87` | i8…i64 | two's complement LE |
| `0x88` / `0x89` | f32 / f64 | 4/8 bytes LE |
| `0xB9` n | **structure** | n members, declaration order |
| `0xBA` n | array | n elements |
| `0xBB` n | map | n key,value pairs |
| `0xBC` len | binary | raw bytes |
| `0xBD` len | UTF-8 string | |
| `0xBE` | empty (optional-none) | — |

A `DEPTHAI_SERIALIZE(Struct, a, b, c)` declaration therefore emits:

```
B9 03 <a> <b> <c>
```

Nested structs nest naturally: the Camera properties block begins
`B9 18 B9 1D …` = a 24-member struct whose first member is a 29-member
struct (`initialControl`, a `RawCameraControl`).

## Diagnostics map

Host-visible error strings come straight from `nop`; they identify the
failure precisely:

| String | Meaning |
|--------|---------|
| `Invalid Member Count` | blob member count ≠ compiled-in struct ⇒ **version skew between host structs and firmware** |
| `Unexpected Encoding Type` | tag where another was expected ⇒ wrong field type order |
| `Invalid Container Length` | array/map length mismatch |
| `cannot use at() with key …` | nlohmann key lookup — a *required* JSON key missing from the schema |

## Worked example — decoding a real properties blob

The flash graph's Camera node properties begin:

```
B9 18            struct, 24 members
  B9 1D          member 1: struct, 29 members  (RawCameraControl)
    00           cmdMask = 0
    00           autoFocusMode = OFF(0)
    82 00 00 00 82?? — see reference page for the full 29
    …
```

and its tail carries the camera configuration:
resolution index 2 (4K), fps 30.0, preview 300×300, video/still sizes −1
(disabled), lens seed 130.

## The reference tables

[09 – Node & struct reference](09-node-reference.md) lists every struct
layout relevant to this firmware, with the member counts, orders, and
the values found in the shipped graph — sufficient to construct
byte-compatible blobs from any host language.

## Practical rules

1. **Decode the device's blob first**, then write the emitter — never
   the other way around.
2. Member count mismatches are always version skew, not corruption.
3. `tl::optional` fields encode as their value's envelope when present,
   `0xBE` when empty (the shipped blobs show both).
4. Strings are not NUL-terminated on the wire; the length byte rules.

## Related pages

- [05 – Host protocol](05-host-protocol.md)
- [09 – Node & struct reference](09-node-reference.md)
