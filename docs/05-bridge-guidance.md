# 5. Bridge guidance (SOFAR ME3000SP ↔ AlphaESS ↔ ANT BMS)

This is the practical "so what" for building something like `AntBmsToCan` for an
AlphaESS Smile 5 setup.

## 5.1 Sofar configured as "5. Alpha. ESS"

The Sofar side of that battery type is the Pylontech CAN message set at 500 kbit/s
with 11-bit IDs (see `02-alphaess-protocol.md`). That is the **same message set
`AntBmsToCan` already sends** to the Sofar when it is set to "1. PYLON":

(The "1. PYLON" handler itself differs in details - signed `0x356` temperature, `"PYLON"` / `"PN"` giving
detected code 1 - see the note at the top of `02-alphaess-protocol.md`.)

| frame | what it must contain for the Sofar (Alpha.ESS handler) |
|-------|---------------------------------------------------------|
| `0x351` | data[0..1] CVL (0.1 V, 300…620, then clamped to 46.0…58.9 V), data[2..3] CCL (0.1 A), data[4..5] DCL (0.1 A), data[6..7] DVL (0.1 V, 300…620, clamped 45.0…52.0 V; if DLC ≤ 6 the firmware uses 45.0 V) |
| `0x355` | data[0..1] SOC (1 %), data[2..3] SOH (1 %) |
| `0x356` | data[0..1] pack voltage (0.01 V), data[2..3] current (0.1 A, + charge), data[4..5] temperature (0.1 °C) |
| `0x359` | data[5] = `'P'`, data[6] = `'N'` (marks the battery as Pylon-type) |
| `0x35E` | ASCII manufacturer, `"PYLON   "` (or anything starting PYLON) |

So for a Sofar set to "Alpha. ESS" you do **not** need to change anything on the
ANT side: the existing Pylontech frames work. The Sofar also emits `0x305` (all
zeros, 1/s) and `0x71F` (all zeros); treat `0x305` as the inverter heartbeat as
usual.

Only the four **[Sofar]** frames (`0x30F`, `0x35A`, `0x35F`, `0x71C`) are beyond
what `AntBmsToCan` sends, and the firmware treats them as optional. If you want
to send them, the meaning of their bits is in `02-alphaess-protocol.md`.

## 5.2 Sofar configured as "4. General Lithium"

If for some reason the Sofar must be on "General Lithium", the bridge must
speak the 29-bit / 250 kbit/s protocol in `03-general-lithium-protocol.md`.
Practical mapping from the ANT data you already have:

* SOC [%] → `0x18F212F3` data[0] = round(SOC * 2.5) (0..250; firmware does `×0.4 %`)
* Temperature [°C] → `0x181F17F3` data[4] = T + 40
* Pack voltage / capacity: the firmware expects `CAPREF = ((d[1]<<8)|d[2])/5`
  at `0x18F212F3`, and uses it as the divisor for the current limits from
  `0x0CF100C0` – the two values must be consistent with each other.
* Charge-voltage limit is not sent directly: the firmware switches between
  54.0 V / 57.6 V depending on the `data[7]` "state" byte (states 3 and 0x0D →
  54.0 V, otherwise 57.6 V) and the limits are clamped internally only there
  (no CVL clamp like in 0x351).
* Alarms go in bit 5 of `data[0], data[2], data[3], data[4], data[5], data[6]`
  of `0x18F214F3`.

This is much more fragile than the Pylontech path and is not recommended unless
you specifically need that battery type.

## 5.3 If the bridge must emulate the AlphaESS battery to the Sofar

Then the bridge sits on the battery side of the Sofar and injects the frames in
`02-alphaess-protocol.md`. Frame for frame that is the classic Pylontech BMS
behaviour – the same code as `PylonCan.cpp` in `AntBmsToCan` applies, with these
Sofar-specific points from the firmware:

* `0x351` CVL is rejected (whole frame flagged invalid) if outside 30.0…62.0 V;
  DVL likewise (and defaults to 45.0 V if the frame DLC is ≤ 6).
* Keep sending at ~1 Hz; the inverter itself sends `0x305` every second and
  `0x71F` right after. A dropped/heartbeat-less stream is what the normal
  Pylontech "BMS lost" logic reacts to.
* `0x359` matters only for the `'P','N'` signature here.
* `0x35E` should start with `PYLON` for the Pylon brand branch to be taken.

## 5.4 If the bridge has to talk to an AlphaESS inverter/battery

The ME3000SP "Alpha. ESS" entry in the manual is for the **M48112-P / SMILE-BAT**
packs. The firmware's Alpha.ESS dialect is a Pylontech-family protocol, so the
first thing to test with a CAN analyser on a real AlphaESS system is whether the
AlphaESS device already sends standard Pylontech frames (0x351/0x355/0x356/
0x359/0x35E at 500 kbit/s). If that is the case, a plain Pylontech translation
(as in `PylonCan.cpp`) is all that is needed in the other direction as well.

Things the Sofar does that a plain "Pylontech" bridge may not expect:

* `0x71F` (all zero) is sent by the inverter in addition to `0x305`.
* `0x30F`, `0x35A`, `0x35F`, `0x71C` are Sofar-defined; do not send them
  unless you know what you are doing, they only flip internal flags/alarm bits.

## 5.5 Firmware facts that are easy to get wrong

| fact | value |
|------|-------|
| Sofar BMS port | CAN2 (`0x40048000`), no hardware acceptance filter |
| Pylon-family baud | 500 kbit/s, standard 11-bit |
| General Lithium baud | 250 kbit/s, 29-bit extended |
| Heartbeat from inverter | `0x305` every ~1 s, 8×00, plus `0x71F` 8×00 |
| DLC-sensitive fields | `0x351` DVL only when DLC > 6 (else 45.0 V); `0x355` SOH only if DLC > 2; `0x356` extra word only if DLC > 6 |
| Clamps applied to `0x351` | CVL 46.0–58.9 V; CVL+1.0 V→ 47.0–59.3 V; DVL 45.0–52.0 V |
| "invalid frame" path | `0x351` with CVL/DVL outside 30.0–62.0 V takes the error branch (handler result ≠ 0, flag `0x2007C148`) |

## 5.6 "So can I just put an AlphaESS Smile 5 in place of the ME3000SP and feed it ANT frames?"

Be careful: only proved one half of the story.

* What is proven (ME3000SP v3.40 firmware + manual): the **Sofar** in "5. Alpha.
  ESS" mode behaves as a **Pylontech-family CAN host** (500 kbit/s, 11-bit,
  0x351/0x355/0x356/0x359/0x35E + optional Sofar extras). I.e. an AlphaESS
  SMILE-BAT style battery is expected to speak a Pylontech-like message set.
* What is **not** proven here: what the **AlphaESS SMILE5-INV** inverter itself
  wants on its RJ45 "BMS COM" port. The AlphaESS SMILE5 manual only says to set
  "Battery type: SMILE5-BAT" in the app; it does not describe the BMS protocol
  or third-party batteries. No AlphaESS inverter firmware was decompiled for
  these notes.
* Consequence: because the battery is Pylontech-family, the Smile 5 inverter is
  *likely* also Pylontech-family on its BMS port — but that must be confirmed
  by sniffing, and the Smile 5 may add quirks (extra frames, a handshake, a
  "Battery Ready" contact/flag, CAN vs RS485 wiring on the RJ45, its own baud).

If you go that route, verify before trusting it:

1. Sniff the "BMS COM" RJ45 link of a working SMILE5-INV + SMILE-BAT pair
   (try 500 kbit/s and 250 kbit/s, 11-bit and 29-bit) and compare the IDs with
   doc 02 (Pylontech set) and doc 03 (Sofar 29-bit set).
2. Check the RJ45 pinout (AlphaESS uses its own cable, not a generic CAN
   DB9; you need the CAN_H/CAN_L/GND pins of the BMS COM socket).
3. In the Smile 5 app look at the "Battery Function"/"Battery Ready"/"SOC
   Calibration" settings the manual mentions; set battery type = SMILE5-BAT.
4. Electrically the SMILE5 is a 5 kW machine fed by 48–51.2 V LFP packs
   (M4856-P, SMILE-BAT-5.8/10.1/10.3/13.3P). Size your ANT-BMS pack, breaker,
   fuse and wiring for the full inverter power (up to ~100 A at 50 V) — a
   plain "Pylontech CAN" emulation only solves the comms, not the power side.

**Where the SMILE5 protocol lives (board-level observation):** in a SMILE5-INV
the only board carrying MCUs is the single **communications board** (it serves
CAN, LAN, RS485, meter/DRM ports); the other logic board is the **DSP** (power
stage) and the rest are relay/connector/capacitor boards.