# 2. Alpha.ESS battery type – complete CAN protocol

Applies to: battery type code **4** (5th menu entry, "5. Alpha. ESS"), handler
function **`0x5118C`**, CAN bus parameters: **500 kbit/s**, standard 11-bit IDs
(CAN 2.0A), battery transmits every ~1 s.

This handler accepts the Pylontech BMS CAN message set plus four Sofar-specific
IDs. The bits that differ from vanilla Pylontech are marked **[Sofar]**.

> **Note (AntBmsToCan, Dec 2026 cross-check):** this file describes the type-4 (Alpha.ESS) handler
> `0x5118C`.  The type-0 **"1. PYLON"** handler `0x50340`, which AntBmsToCan's ME3000 Pylon mode talks to,
> was disassembled separately and differs: the `0x356` temperature is **signed** (sign-extended at
> 0x505aa); `"PYLON"` in `0x35E` (0x507aa) or `'P' 'N'` in `0x359` (0x50946) set the detected battery
> code to **1**, and anything else (LEGACY's `"PYLOYLON"`) to 4 (0x507ca); `0x35C` is not read at all;
> `0x355` d6-7 is stored without a DLC check (0x50548), so keep it DLC 8; `0x351` is dropped whole if
> CVL or DVL is outside 30.0-62.0 V, else CVL is clamped to 46.0-58.9 V and DVL to 45.0-52.0 V.  Details
> in `inverter-modes.md`, *Cross-checked against both firmwares*.

## 2.1 Frames sent by the inverter (ME3000SP → battery)

| ID | DLC | Payload | Meaning |
|----|-----|---------|---------|
| `0x305` | 8 | `00 00 00 00 00 00 00 00` | Pylontech heartbeat / "inverter alive". Sent about once a second (period comes from the protocol scheduler; the sender spaces the two frames by 10 ms). |
| `0x71F` | 8 | all zeros | **[Sofar]** second periodic query. Not in the Pylontech document; the same value is also sent for all other battery types except General Lithium. |

There is also a boot/announce probe `0x305` with payload
`00 01 02 03 04 05 06 07` (routine `0x4AB28`; it then waits up to 120 ms for a
frame `0x…` reply of value `0x0A` from the comms layer). On a normal bus, only
the periodic `0x305` and `0x71F` matter.

## 2.2 Frames the inverter accepts (battery → ME3000SP)

The handler only looks at these IDs. Any other ID is ignored silently. All
multi-byte values are little-endian.

| ID | DLC | Contents |
|----|-----|----------|
| `0x351` | 8 | Charge voltage limit, charge current limit, discharge current limit, discharge voltage limit |
| `0x355` | ≥2 | SOC (u16, 1 %) + if DLC>2 SOH (u16, 1 %) |
| `0x356` | ≥6 | Pack voltage (u16 0.01 V), pack current (s16 0.1 A), temperature (u16 0.1 °C); if DLC>6 an extra u16 |
| `0x359` | ≥7 | Alarm/status frame; carries `'P','N'` in data[5],data[6] |
| `0x35A` | ≥3 | **[Sofar]** extra alarm bits |
| `0x35E` | ≥5 (8 written) | Manufacturer name ASCII (`"PYLON…"` / `"AM…"` / other) |
| `0x35F` | ≥4 | **[Sofar]** battery info frame, two u16 words |
| `0x30F` | ≥1 | **[Sofar]** state/control byte |
| `0x71C` | ≥0 | **[Sofar]** "status 2" frame (data ignored) |

### 0x351 – limits (Pylontech layout)

| bytes | type | unit | field | validated? | stored in |
|-------|------|------|-------|------------|-----------|
| 0–1 | u16 | 0.1 V | charge voltage limit (CVL) | must be 300…620 (30.0–62.0 V) else the frame is flagged invalid | `0x2007EDE8+0x06` |
| 2–3 | u16 | 0.1 A | charge current limit (CCL) | none | passed to control via `0x33E38`, value ×10 |
| 4–5 | u16 | 0.1 A | discharge current limit (DCL) | none | passed to control via `0x33E38`, value ×10 |
| 6–7 | u16 | 0.1 V | discharge voltage limit (DVL) | only when DLC > 6; 300…620 else invalid. If DLC ≤ 6 DVL defaults to 450 (45.0 V) | `0x2007EDE8+0x0C` |

Post-processing done by the firmware (important for a bridge):

* CVL is **clamped** to 460…589 → 46.0 … 58.9 V.
* DVL is **clamped** to 450…520 → 45.0 … 52.0 V.
* An extra "max charge voltage" is derived: `min(max(CVL + 10, 470), 593)` →
  CVL + 1.0 V clamped to 47.0 … 59.3 V, stored at `0x2007EDE8+0x0A`.
* CCL and DCL are multiplied by 10 and passed as 0.01 A units to routine
  `0x33E38` (charge/discharge current limit setter).
* If CVL or DVL fails the range check the frame is treated as invalid (the
  handler returns the "frame not accepted" path).

Example: a 53.2 V / 60 A / 60 A battery would send
`351 14 02 58 02 58 02 14 02` (0x0214=532 → 53.2 V, 0x0258=600 → 60.0 A).

### 0x355 – SOC / SOH

| bytes | type | unit | field | stored in |
|-------|------|------|-------|-----------|
| 0–1 | u16 | 1 % | SOC | `0x100011EE+0x58` |
| 2–3 | u16 | 1 % | SOH (only if DLC > 2) | `0x2007EDE8+0x30` |

### 0x356 – voltage / current / temperature

| bytes | type | unit | field | stored in |
|-------|------|------|-------|-----------|
| 0–1 | u16 | 0.01 V | pack voltage | `/10` → `0x2007EDE8+0x2E` (0.1 V) |
| 2–3 | s16 | 0.1 A | pack current, positive = charging | `×10` → `0x2007EDE8+0x2C` (0.01 A) |
| 4–5 | u16 | 0.1 °C | temperature | `/10` → `0x2007EDE8+0x32` and `0x100011EE+0x36` (°C) |
| 6–7 | u16 | – | extra word, stored only if DLC > 6 (not interpreted further) | `0x2007EDE8+0x22` |

### 0x359 – alarms / warnings

The handler checks `data[5] == 'P' (0x50)` and `data[6] == 'N' (0x4E)` (the
Pylontech "PN" signature). If both are present it marks the battery as
identified: `[0x1000055F]=1`, `[0x10000560]=1`, `[0x1000055D]=1`
(brand = PYLON). In all cases it also sets `[0x10000577]=1` (a "0x359 seen"
latch used by the manufacturer-name logic).

### 0x35A – [Sofar] extra alarm bits

Bits are copied into the runtime alarm byte `0x2007EDE8+0x2A`:

| target bit | source |
|------------|--------|
| bit 0 | `data[2].bit0` OR `data[1].bit6` |
| bit 1 | `data[2].bit4` |
| bit 2 | `data[0].bit2` |
| bit 3 | `data[0].bit4` |
| bit 4 | `data[0].bit6` |
| bit 5 | `data[0].bit6` (same source as bit 4 in v3.40) |
| bit 6 | `data[1].bit0` |
| bit 7 | `data[1].bit0` (same source as bit 6) |

(The duplicated sources are what the compiled code does; the alarm byte is
consumed by the BMS-protection logic further up the firmware.)

### 0x35E – manufacturer name

* `data[0..4] == "PYLON"` → brand = PYLON: `[0x1000055F]=1`,
  `[0x1000055D]=1`, `[0x10000560]=1`.
* `data[0..1] == "AM"` and the latch `[0x10000577]` is set → "AMASS" branch:
  `[0x1000055F]=1`, `[0x10000560]=0`, `[0x10000559]=1`, `[0x1000055D]=0`,
  clears the latch.
* anything else → the 8 payload bytes are copied to the manufacturer-name
  buffer at `0x10000562`.

### 0x35F – [Sofar] battery info

* `data[2..3]` → `0x2007EDE8+0x1C` (u16, e.g. a capacity/energy figure).
* `data[4..5]` → `0x2007EDE8+0x02` — written only if the "changed" flag
  `[0x1000055E]` is still 0; a change sets `[0x1000055E]=1`.

### 0x30F – [Sofar] state/control

Clears the flag word `0x2007EDE8+0x1A`, then by `data[0]`:

* `data[0] == 1` → set the flag with value 4 (bit 2) only;
* `data[0] == 2` → leaves all three flags cleared (bits 0,1,2 = 0);
* otherwise → set the flags with values 1 and 2 (bits 0 and 1), keep value 4
  (bit 2) cleared;

then stores `10` into `0x2007C156`.

### 0x71C – [Sofar] status

No payload is decoded; sets `[0x1000055F]=1` and `[0x10000560]=2`.

## 2.3 Minimal set a battery/bridge must send

The firmware does not *require* all frames (each is optional and independent):

* `0x351` – needed to set charge/discharge voltage & current limits.
* `0x355` – needed for SOC (otherwise the inverter keeps its own model).
* `0x356` – needed for pack voltage/current/temperature.
* `0x359` – recommended (Pylontech requires it; the `"PN"` bytes make the
  firmware mark the battery as a Pylon-type battery).
* `0x35E` – send `"PYLON"`-style name to get the Pylon identification branch.
* `0x30F`, `0x35A`, `0x35F`, `0x71C` are optional Sofar extensions; only send
  them if you know their content (they affect the flag/alarm bytes).

The one-second cadence from the Pylontech spec (all frames once per second)
is what the inverter expects; it also sends `0x305` itself once per second and
`0x71F` alongside.
