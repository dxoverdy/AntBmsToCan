# 6. How to re-check

## 6.1 The key addresses (so you can re-check)

| what | address |
|------|---------|
| battery type variable (`u16`) | `0x2007EDE8` |
| BMS runtime struct (charge limits etc.) | `0x2007EDE8…` (fields +0x02, +0x06, +0x0A, +0x0C, +0x1A, +0x1C, +0x22, +0x2A, +0x2C, +0x2E, +0x30, +0x32 …) |
| SOC slot | `0x100011EE+0x58`, temperature slot `0x100011EE+0x36` |
| protocol context (function pointers) | `0x2007EED0` (handlers at +0x24…+0x3C) |
| RX frame buffer | `0x2007EDC0` |
| CAN2 RX ISR | `0x1ACAC` |
| CAN2 TX template sender | `0x3CDC0` (+0x18 in ctx) |
| CAN2 "0x305 data 00..07" probe | `0x4AB28` (+0x1C in ctx) |
| RX dispatch + handler index table | `0x50BA0`, table at `0x614EC` |
| rx handlers | `0x50340` (type 0), `0x50C74` (1,2), **`0x50030` (3)**, **`0x5118C` (4)**, `0x51668` (5), `0x50AB0` (6) |
| baud-rate selection (`type==3` → 250 k) | `0x1AB64` (see `0x1AB74–0x1AB86`) |
| battery-type apply/re-init | `0x2384C` (special-cases type 4 at `0x238EC`) |
| default parameter table (7 × 36 B) | `0x61064` |
| TX template frame records | `0x614FC` (`0x305`), `0x61508` (`0x71F`), `0x61514` (`0x305` 00..07), `0x61520` (`0x0CF200A0` ext) |
| TX descriptor table | `0x61544` |
| Pylon-family forced-full-charge logic (types 1,4) | `0x24232` |

## 6.2 How each main claim was established

* **CAN is CAN2 + message object layout** – the BMS helpers hard-code
  `0x40048000`; the receive routine `0x1AE92` / send `0x1AEF4` move the words
  to/from `RDA/RDB`, `TDA/TDB` and use the `CMR` "release buffer" command.
* **Battery type selects the handler** – `0x50BA0` reads the 16-bit value at
  `0x2007EDE8`, bounds it to 7, looks up `0x614EC[idx]` (identity 0..6) and
  calls `ctx[0x24 + 4*h]`.
* **Encoder/decoder of each frame** – the handler listings: every
  `data[i] → field` mapping in docs 02/03 is the literal `ldrb`/`ldrh`/`strh`
  chain of the handler function (e.g. `0x511EE` is the `0x351` branch of the
  type-4 handler; `0x51356` its `0x356` branch, etc.). Scale factors are the
  literal multiply/divide constants in the code (`sdiv #0xa`, `lsls #3`, …).
* **Baud 250 k for type 3** – the `ldr r1,=0x3d090` (250000) / `=0x7a120`
  (500000) pair around `0x1AB74`.
* **TX frames per type** – the descriptor/record tables at `0x61544` /
  `0x614FC` and what `0x3CDC0` does with them; the ext record at `0x61520`
  has ID `0x0CF200A0` (was also found by the 29-bit arithmetic in the
  type-3 handler: it compares incoming IDs against `0x0CF100C0`,
  `0x181F17F3`, `0x18F212F3`, `0x18F214F3`).
* **Battery-type = menu order** – manual table; and the code special-casing
  type 4 next to type 1 for the Pylon-family "force full charge after 30 days
  below 95 %" behaviour, matching the release notes about Pylon-type logic
  and AlphaESS being a Pylontech-OEM pack.

## 6.3 Confidence / things to verify on the bench

* **High confidence**: CAN architecture, baud-rate selection, handler
  dispatch, the frame IDs and data-field decodes in docs 02 and 03 (they are
  literal code translations).
* **Medium confidence**: the *names* attached to codes 0/1/2/5/6 in v3.40 (the
  string list changed across releases). The two that matter here – code 3 =
  General Lithium and code 4 = Alpha.ESS – follow from the manual numbering
  and the "Pylon-family" special case.
* **Quick bench check**: set the inverter to "General Lithium" (4th item) and
  observe 250 kbit/s / 29-bit frames vs "Alpha. ESS" (5th item) 500 kbit/s /
  11-bit frames. That distinguishes the two mappings immediately.
* A few field names are inferred from their effect (e.g. `0x35F` words,
  `0x35A` alarm bit positions, the "CAPREF" divisor); the numeric behaviour is
  what to rely on.
