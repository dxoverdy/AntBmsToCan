# 3. General Lithium battery type – complete CAN protocol

Applies to: battery type code **3** (4th menu entry, "4. General Lithium"),
handler function **`0x50030`**, CAN bus parameters: **250 kbit/s**, **29-bit
extended IDs** (CAN 2.0B).

This is SOFAR's own ("SOFAR'S BMS CAN communication protocol") protocol. It is
unrelated to Pylontech. Everything below is the literal behaviour of the v3.40
handler; several fields are not self-explanatory and are described by their
effect on the inverter rather than by a guessed name.

## 3.1 Frames sent by the inverter (ME3000SP → battery)

| ID (29-bit) | DLC | Payload | Notes |
|-------------|-----|---------|-------|
| `0x0CF200A0` | 8 | `FF 05 02 00 01 03 01 04` | The only frame the inverter sends in this mode, repetitive (once per cycle). |

## 3.2 Frames the inverter accepts (battery → ME3000SP)

| ID (29-bit) | Role |
|-------------|------|
| `0x0CF100C0` | State/limits frame (flags + two limit words) |
| `0x181F17F3` | Temperature |
| `0x18F212F3` | Main data frame: SOC, capacity reference, energy, state → charge voltage limits |
| `0x18F214F3` | Alarm/limit flag frame |

Other IDs are ignored (`0x50148` → unhandled path).

## 3.3 0x0CF100C0 – state + current-limit frame

```
data[0] bits:
   bits 7..6 == 0b01  -> state flag A  (internal flag bit 0)
   bits 7..6 == 0b10  -> state flag B  (internal flag bit 2)
   bits 5..4 == 0b01  -> state flag C  (internal flag bit 1)
```

The handler first clears the "battery flags" word (`0x2007EDE8+0x1A`), then:

* if flag A or flag B is set:
  `lim0 = ((data[3]<<8) | data[4]) * 1000 / CAPREF`
  (CAPREF = the capacity reference from `0x18F212F3`, see below; if CAPREF ≤ 300
  the previous value at `0x2007C1E8` is used),
* if flag C is set:
  `lim1 = ((data[1]<<8) | data[2]) * 1000 / CAPREF`
  (fallback `0x2007C1EA`),
* the two results are handed to `0x33E38(lim0, lim1)`.

`0x33E38` takes (r0, r1) = (charge current limit, discharge current limit):
the same call is made from the `0x351` handler of the Pylon-type handlers
with (charge current, discharge current) in that order. So `lim0`
(data[3..4] / flags A,B) is the **charge** current limit and `lim1`
(data[1..2] / flag C) the **discharge** current limit, both expressed as a
per-mille fraction of CAPREF.

The handler also uses `data[6]` as a "step" value: with the previously stored
state byte (see 3.5) equal to `0x18` the value `data[6] * 56` is computed,
otherwise `data[6] * 112`. The result is compared with the u16 at
`0x2007EDE8+0x02` and, if different, stored there and the "changed" flag
`0x1000055E` is set.

## 3.4 0x181F17F3 – temperature frame

```
temperature_degC = data[4] - 40          (u8, offset-40)
```

Stored at `0x2007EDE8+0x32` and `0x100011EE+0x36` (same slots the Pylon-style
0x356 temperature goes to).

## 3.5 0x18F212F3 – main data frame

| bytes | interpretation | effect |
|-------|----------------|--------|
| 0 | SOC = `data[0] * 4 / 10` % (integer) | stored at `0x100011EE+0x58` (SOC). Special case: if state flag A is set and the "mode" at `0x100011EE` is 2 and SOC ≥ 100, SOC is clamped to 99. |
| 1–2 | `CAPREF = ((data[1]<<8) | data[2]) / 5` | stored at `0x2007EDE8+0x2E` and used as the divisor by the 0x0CF100C0 current computation and **overwrites** the normal pack-voltage field (0.1 V slot) |
| 3–4 | `((data[3]<<8) | data[4]) - 32000`, then `× 10` (s16) | stored at `0x2007EDE8+0x2C` ("current" slot) |
| 5–6 | `x = (data[5]<<8) | data[6]`; `value = (x % 100) + (x / 100) * 10000` | stored at `0x2007EDE8+0x1C` (a "decimal packed" value: two decimal digits are kept, the rest is scaled by 10000) |
| 7 | state byte | stored at `0x10000576`. Then the charge-voltage limit is switched: if state is `3` or `0x0D` → charge voltage = 540 (54.0 V) and "max charge voltage" = 570 (57.0 V); otherwise charge voltage = 576 (57.6 V) and "max" = 585 (58.5 V). If the limit changed, the "changed" flag `0x1000055E` is set. |

The code checks `[0x1000055E]` (the "changed" flag): the parts guarded by it
(state byte and the 0x35F-analog) are only applied while no change is pending.

## 3.6 0x18F214F3 – alarm flags

The runtime alarm byte `0x2007EDE8+0x2A` is assembled from **bit 5** of several
data bytes:

| target bit | source |
|------------|--------|
| bit 0 | `data[2].bit5` OR `data[3].bit5` |
| bit 2 | `data[4].bit5` |
| bit 3 | `data[6].bit5` |
| bit 4 | `data[0].bit5` |
| bit 5 | `data[0].bit5` (same source as bit 4) |
| bit 6 | `data[5].bit5` |
| bit 7 | `data[5].bit5` (same source as bit 6) |
| bit 1 | not written by this frame |

## 3.7 Notes for a bridge

* You cannot simply reuse the Pylontech message set: different baud rate
  (250 k), different ID width (29-bit) and completely different scaling.
* Minimum sensible set to keep the inverter fed: `0x18F212F3` (SOC + voltage
  limit + state), `0x0CF100C0` (current limits), `0x181F17F3` (temperature),
  `0x18F214F3` (alarms). Without the periodic `0x0CF100C0`/`0x18F212F3` the
  inverter keeps its default limits from the parameter table (`540`/`6500`).
* The 250 kbit/s baud rate makes it awkward to combine with 500 kbit/s
  Pylontech hardware on the same bus; a bridge needs two independent CAN
  controllers (or external transceivers), as in the existing project design.
* Because so few values have obvious public documentation, expect to have to
  experiment (in particular CAPREF and the `data[6]` step value in
  `0x0CF100C0`, which divide/multiply the current limit).
