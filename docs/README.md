# AntBmsToCan documentation

## Using and building AntBmsToCan (v3)

| file | contents |
|------|----------|
| [battery-limits.md](battery-limits.md) | Who stops charging and discharging, and when: every limit on one ladder, in plain English. |
| [hardware.md](hardware.md) | Parts and every connection of the v3 board (ESP32, SN65HVD230 or MCP2515, OLED, keypad, BMS). |
| [can-hardware.md](can-hardware.md) | The MCP2515/TJA1050 design checked against the datasheets, and the better devices and libraries: the SN65HVD230 on the ESP32's own controller (the v3 build), TJA1051T/3, ACAN. |
| [inverter-modes.md](inverter-modes.md) | The three inverter modes (ME3000 Pylon, ME3000 General Lithium, SMILE5): every frame byte by byte, what's proven and what's inferred, wiring to the SMILE5 (finding the CAN pair with a meter), and the SMILE5 bench test plan. |
| [settings.md](settings.md) | Every setting, generated from the firmware's table. |
| [modbus.md](modbus.md) | Modbus TCP register map (port 502). |
| [panel/](panel/) | Screenshots of the front panel (from `tools/panel-sim`). |

The protocol research below is what the inverter modes are built from.

## SOFAR ME3000SP v3.40 and AlphaESS SMILE5 – battery CAN protocol documentation

### Files

| file | contents |
|------|----------|
| `01-can-architecture.md` | ME3000SP - How the inverter's CAN hardware, frame objects, RX dispatch and battery-type logic are built. Also the per-battery-type default parameter table. |
| `02-alphaess-protocol.md` | ME3000SP - **Alpha.ESS** battery type – every frame sent and received, field by field. |
| `03-general-lithium-protocol.md` | ME3000SP - **General Lithium** battery type – every frame sent and received, field by field. |
| `04-other-battery-types.md` | ME3000SP - Short summary of the other battery types (PYLON, PYLON-AH/DARFON, DEFAULT, SOLTARO/WECO, 7th internal type) for context. |
| `05-bridge-guidance.md` | Practical notes if you build a CAN bridge (Sofar ↔ AlphaESS Smile 5 ↔ ANT BMS), including limits, clamps and gotchas found in the code. |
| `06-recheck.md` | Main claims. |
| `07-appendix` | Key snippets for the SOFAR firmware. |
| `08-smile5-ems-bms-protocol.md` | **AlphaESS SMILE5 EMS BMS CAN protocol** — 500 kbit/s, 29-bit extended IDs; full TX/RX table + its relationship to the SOFAR "General Lithium" protocol. |

## Update with SMILE5 protocol (see doc 08)

The AlphaESS SMILE5's own battery CAN (EMS board ↔ BMS, STM32 firmware turned out
to be the **same 29-bit protocol family as the SOFAR "4. General Lithium" mode**,
not the Pylontech-family set of SOFAR's "5. Alpha. ESS" mode:

* 500 kbit/s, 29-bit extended IDs;
* EMS → BMS: `0x0CF200A0` payload `FF 05 02 00 01 03 01 04` (byte-identical to
  SOFAR's General-Lithium request) and a `0x0CF200C0` AA/55 handshake;
* BMS → EMS: `0x0CF100C0`, `0x181F17F3`, `0x18F212F3`, `0x18F214F3` (same IDs
  and the same SOC/temperature/state formulas as SOFAR's General-Lithium
  handler), plus a number of extra IDs.

So: SOFAR "General Lithium" = the AlphaESS Smile5 / SMILE-BAT protocol family;
SOFAR "Alpha. ESS" is a *different*, Pylontech-like battery type. Details and
addresses in `08-smile5-ems-bms-protocol.md`.
## Short answer to the two questions

**1. Is the AlphaESS battery communication "highly proprietary" or "typical BMS CAN"?**

It is **essentially the Pylontech BMS CAN protocol** (standard 11-bit CAN 2.0A,
**500 kbit/s**, once per second), with a small number of extra IDs that Sofar
uses on top of the Pylontech set:

* Standard Pylontech frames seen on the wire: `0x351` (charge/discharge limits),
  `0x355` (SOC/SOH), `0x356` (V/I/T), `0x359` (alarms/warnings, with the
  `'P'`/`'N'` bytes), `0x35E` (manufacturer name, `"PYLON..."`).
* Sofar extras used by the "Alpha.ESS" type: `0x30F`, `0x35A`, `0x35F`, `0x71C`
  (the "Alpha.ESS" handler also *looks for* `"PYLON"` / `"AM…"` in `0x35E`).
* Inverter → BMS: `0x305` every second (all zeros – the Pylontech heartbeat),
  plus `0x71F` (this variant also sends it periodically, all zeros).

So it is *not* highly proprietary: a battery (or bridge) that talks standard
Pylontech CAN 0x351/0x355/0x356/0x359/0x35E satisfies the Sofar "Alpha.ESS"
selection (same message set your `AntBmsToCan` project already emits for the
Sofar "PYLON" selection). The AlphaESS SMILE-BAT / M48112-P pack in the manual
is itself a Pylontech-OEM style BMS, which is why this protocol is so close to
Pylontech's.

**2. What about "General Lithium"?**

**That one is genuinely proprietary.** The "General Lithium" battery type is
Sofar's own BMS CAN protocol ("all batteries that comply with SOFAR'S BMS CAN
communication protocol" per the ME3000SP manual). In v3.40 it is:

* **250 kbit/s** (the firmware programmes 250 000 bit/s for battery type 3,
  500 000 for all other types),
* CAN 2.0B **29-bit extended identifiers**,
* inverter → BMS: a single frame `0x0CF200A0` (periodic),
* BMS → inverter: `0x0CF100C0`, `0x181F17F3`, `0x18F212F3`, `0x18F214F3`,
* payloads use Sofar-specific encodings (e.g. SOC = `data[0] * 0.4 %`, battery
  temperature = `data[4] - 40`, alarm bits are bit 5 of several data bytes,
  charge voltage limit switches between 54.0 V and 57.6 V depending on a state
  byte).

There is no public specification for it (the ME3000SP manual just says "all
batteries that comply with SOFAR'S BMS CAN communication protocol"); the tables
in `03-general-lithium-protocol.md` are the decode of the v3.40 implementation.

## How the battery types map to code numbers (important)

It keeps a 16-bit "battery type" value at `0x2007EDE8`. The ME3000SP
manual numbers the options in the order

```
1. PYLON   2. DARFON   3. DEFAULT   4. General Lithium   5. Alpha. ESS   6. SOLTARO
```

and the ME3000SP uses 0-based codes for the same order, i.e.

| code | manual option | handler address | protocol family |
|------|---------------|-----------------|-----------------|
| 0 | 1. PYLON | `0x50340` | Pylontech 11-bit/500k + `0x30F/0x35A/0x35F/0x71C` |
| 1 | 2. DARFON / PYLON-AH (renamed in v3.x) | `0x50C74` | Pylontech 11-bit/500k subset |
| 2 | 3. DEFAULT (lead-acid; CAN normally unused) | `0x50C74` | Pylontech 11-bit/500k subset |
| 3 | **4. General Lithium** | `0x50030` | **Sofar proprietary 29-bit @250 kbit/s** |
| 4 | **5. Alpha. ESS** | `0x5118C` | **Pylontech-style 11-bit/500k + extras** |
| 5 | 6. SOLTARO / WECO-like | `0x51668` | Pylontech-style + `0x370/0x380` |
| 6 | internal 7th type | `0x50AB0` | brand-detection variant (`PYLON` / `AM…`) |

Notes / confidence:

* "code 3 = General Lithium" rests on (a) the manual ordering above and (b) the
  fact that General Lithium is defined as *Sofar's own* CAN protocol and code 3
  is the only handler that is not a Pylontech derivative.
* "code 4 = Alpha.ESS" follows from the same ordering, and is consistent with
  the runtime code that treats type 4 (and 1) as "Pylon family" (e.g. the
  "force full charge if SOC stays < 95 %" logic at `0x24232` special-cases
  types 1 and 4).
* The v3.40 string pool no longer contains "DARFON"/"SOLTARO" but contains
  `PYLON-AH`, `WECO`, `AMASS`, `LG Smart`, `Alpha.ESS`, `General Lithium`,
  `DEFAULT` – release notes say the list/order was shuffled in v2.90
  ("delete Naxin/DARFON, add LG, adjust battery display order"). The *codes*
  for General Lithium (3) and Alpha.ESS (4) are the ones that matter here and
  they are stable in the code.
* **You can verify the baud-rate split in one minute:** put the inverter on
  "General Lithium" (4th item) and the CAN bus runs at 250 kbit/s with 29-bit
  frames; on "Alpha.ESS" (5th item) it is 500 kbit/s, 11-bit.
  (In the LCD menu the items are numbered; the 4th item is General Lithium and
  the 5th is Alpha. ESS in the current ME3000SP manual.)
