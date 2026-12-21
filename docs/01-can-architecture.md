# 1. ME3000SP v3.40 CAN architecture (battery port)

## 1.1 The hardware path

* Main controller: NXP **LPC176x** (Cortex‑M3).
* There are two on-chip CAN controllers:
  * `CAN1` at `0x40044000`
  * `CAN2` at `0x40048000`
  The battery/BMS protocol code drives **CAN2 (`0x40048000`)**; every BMS
  send/receive helper hard-codes `0x40048000`. CAN1 is used by other code.
* Acceptance filter block `CANAF` is at `0x4003C000` (filter RAM `0x40038000`);
  the driver clears both in its init routine (`0x1AD28`), i.e. the battery
  handler does its own software filtering by ID (see 1.4).
* The CAN driver API used by the BMS code:
  * `0x1AD28` CAN init (`CANx, baudrate`) – programs bit timing, CANAF, etc.
  * `0x1AEF4` send a message object
  * `0x1AE92` read a received message object
  * `0x1ADE8` read status; `0x1AC3C`/`0x1AC34`/`0x1AE88` release/ack helpers
  * `0x1ACAC` **CAN2 receive ISR** (see 1.4)

## 1.2 CAN frame object layout in RAM

Everywhere in the BMS code the message object is this 0x14-byte struct:

| offset | contents |
|--------|----------|
| +0x00 | `uint32_t ID` (11-bit standard or 29-bit extended; the driver sets the "extended" bit when +0x10 == 1) |
| +0x04 | `data[0..3]` |
| +0x08 | 2 unused bytes (the driver always leaves a 2-byte hole here) |
| +0x0A | `data[4..7]` |
| +0x0E | `DLC` (number of data bytes, normally 8) |
| +0x0F | `Type` (RTR bit: 0 = data frame) |
| +0x10 | `Format` (0 = standard 11-bit, 1 = extended 29-bit) |

The two 4-byte data halves with the 2-byte hole are visible in the receive
routine at `0x1AE92` and the send routine at `0x1AEF4`:

* receive copies the hardware `RDA` word to `+0x04` and `RDB` word to `+0x0A`;
* send packs `+0x04` into `TDA` and `+0x0A` into `TDB`.

(That is why the handlers read `data[0..3]` from byte offsets `+4..+7` and
`data[4..7]` from `+0x0A..+0x0D`. It is just a layout quirk – it is still a
normal 8-byte CAN payload in `data[0..7]` order.)

## 1.3 The battery-type variable and baud rate

* The 16-bit battery type lives at **`0x2007EDE8`** (first field of a larger
  "BMS runtime" struct; other fields: charge/discharge limits, SOC, V/I/T,
  alarms – see doc 02/03).
* **Baud rate** – function `0x1AB64` (run at init / after a battery type
  change, `0x2384C`):

  ```
  if (type == 3)  CAN2_Init(0x40048000, 250000);
  else            CAN2_Init(0x40048000, 500000);
  ```

  (`0x3D090` = 250000, `0x7A120` = 500000.) So General Lithium = 250 kbit/s,
  everything else = 500 kbit/s.

* The "battery type" selected in the menu is stored in the same variable; the
  per-type default parameter record is copied from the table at `0x61064`
  (see 1.6).

## 1.4 RX path and dispatch

`0x1ACAC` is the CAN2 receive interrupt handler:

1. `CAN_Receive(CAN2, &msg)` fills the message object at `0x2007EDC0`.
2. Loads the "protocol context" at **`0x2007EED0`**.
3. Takes the callback pointer from `ctx+0x20` (`0x2007EEF0`) and calls it as

   ```
   cb(msg.ID, first 16 bytes of msg as 4 words, msg.Format)
   ```

   i.e. the callback receives the raw message object on the stack: `[sp+0x10]`
   = ID, `[sp+0x14..0x17]` = data[0..3], `[sp+0x1A..0x1B]`/`[sp+0x1C..0x1D]`
   = data[4..7], `[sp+0x1E]` = DLC, `[sp+0x20]` = Format (offsets seen from
   inside the handlers).

The callback is `0x50BA0`:

```
idx = *(uint16*)0x2007EDE8;                    // battery type
if (idx >= 7) return;
h   = handler_index_table[idx];                // table @0x614EC  (values 0,1,2,3,4,5,6)
if (h == 0xFFFF) return;
fn  = ctx.handlers[h];                         // ctx+0x24 + h*4
fn(msg);
```

The handler table (function pointers in the context at `0x2007EED0`):

| index | address | used by battery type |
|-------|---------|----------------------|
| 0 | `0x50340` | 0 (PYLON) |
| 1 | `0x50C74` | 1 (DARFON/PYLON-AH) |
| 2 | `0x50C74` | 2 (DEFAULT) |
| 3 | `0x50030` | **3 (General Lithium)** |
| 4 | `0x5118C` | **4 (Alpha.ESS)** |
| 5 | `0x51668` | 5 (SOLTARO-like) |
| 6 | `0x50AB0` | 6 (internal) |

Each handler does its own `if (ID == …)` filter and simply ignores IDs it does
not know. There is no hardware filter; the acceptance filter block is cleared.

## 1.5 TX path

The same context holds two transmit entry points:

* `ctx+0x18` = `0x3CDC0` – **periodic query sender**. It looks up a small
  descriptor table (`0x61544`, 8-byte records: `{const frame_record* frames;
  uint8_t count; uint8_t rtr; uint16_t delay_ms;}` ("rtr" is really the extended-ID flag: the send
  routine 0x1AEF4 sets TFI bit 31, extended ID, from it; RTR is a separate byte), selected through the
  16-bit table at `0x614EC`), then sends the frame records (each record is
  `{uint32_t id; uint8_t data[8];}`) with `delay_ms` between them (10 ms).
  What this sends **by battery type**:

  | type | frames sent by inverter (payload) |
  |------|------------------------------------|
  | 0,1,2,4,5,6 | `0x305` `00 00 00 00 00 00 00 00`, then `0x71F` `00 00 00 00 00 00 00 00` |
  | 3 (General Lithium) | `0x0CF200A0` (29-bit extended) `FF 05 02 00 01 03 01 04` |

* `ctx+0x1C` = `0x4AB28` – sends one frame from the template table `0x61514`:
  `0x305` with payload `00 01 02 03 04 05 06 07`, then waits for an "OK"
  response with a 120 ms timeout. (A boot/announce style probe; the standard
  Pylontech heartbeat `0x305` is all zeros and is the one in the table above.)

There is also unused code (`0x1A5A0`) that would send up to 15 frames with
`data[1] = 0..14` and `data[0],data[2]` from arguments – a "scan/probe"
routine that is not called in this build.

## 1.6 Per-battery-type default parameters (table at `0x61064`)

7 records of 36 bytes; fields as unsigned 16-bit. Only records 0–5 match the
six menu types (record `i` has its type code in the last field; record 6 has
`0x100`):

| code | f0 | f4 | f6 | f8 | fA | fC | fE | f10 | f12 | f14 | f16 |
|------|----|----|----|----|----|----|----|-----|-----|-----|-----|
| 0 PYLON | 100 | 540 | 6500 | 560 | 450 | 6500 | 420 | 80 | 80 | 4670 | 5208 |
| 1 | 100 | 532 | 6500 | 540 | 470 | 6500 | 460 | 80 | 80 | 4670 | 5208 |
| 2 DEFAULT | 100 | 532 | 6500 | 560 | 470 | 6500 | 460 | 80 | 80 | 4670 | 5208 |
| 3 General Lithium | 112 | 540 | 6500 | 570 | 445 | 6500 | 440 | 90 | 90 | 4670 | 5208 |
| 4 Alpha.ESS | 100 | 540 | 6500 | 560 | 450 | 6500 | 420 | 80 | 80 | 4670 | 5208 |
| 5 | 100 | 532 | 10000 | 540 | 470 | 10000 | 460 | 80 | 80 | 4670 | 5208 |
| 6 | 500 | 535 | 4000 | 545 | 460 | 4000 | 440 | 50 | 50 | 4670 | 5208 |

(Record 3 re-read from the binary in the Dec 2026 cross-check: `112,0,540,6500,570,445,6500,440,90,90,...`
- f8 570 and f10/f12 90/90, corrected above.  The other rows weren't re-checked.)

The scaling is the same as the battery-parameter screens in the manual, so in
practical units: `f4` = max charge voltage 54.0 V / 53.2 V / 53.5 V,
`f6`/`fC` = charge / discharge current limits (65.0 A / 100.0 A / 40.0 A when
read as 0.01 A), `f8` = charge over-voltage protection, `fA` = min discharge
voltage, `fE` = min protection voltage, `f10`/`f12` = SOC/DOD limits (%),
`f14` = 46.70 V "empty discharge voltage", `f16` = 52.08 V "full charge
voltage". The runtime struct at `0x2007EDE8` is seeded from these defaults and
is then overwritten by the values the BMS sends over CAN.

Observe that code 0 (PYLON) and code 4 (Alpha.ESS) have identical defaults –
another sign that Alpha.ESS is treated as a Pylon-family battery.
