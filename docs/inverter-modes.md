# Inverter modes

AntBmsToCan speaks one of three CAN "languages", chosen with **Menu -> Inverter -> Inverter** (or the
web panel, the web API `inverter=0|1|2`, or Modbus holding register 0).  The change applies straight
away: the MCP2515 is re-initialised at the new bit rate and the next cycle goes out in the new format.

| Setting | Inverter battery type to select | Bit rate | IDs | Frames per cycle | Status |
|---|---|---|---|---|---|
| **ME3000 Pylon** (0, default) | SOFAR ME3000SP: **1. PYLON** | 500 kbit/s | 11-bit | 6 (`0x351 0x355 0x356 0x359 0x35C 0x35E`) | **Proven** since 2023 on the live system.  Byte-for-byte unchanged (unit test `test_pylon_legacy_is_unchanged`). |
| **ME3000 GenLi** (1) | SOFAR ME3000SP: **4. General Lithium** | **250 kbit/s** | 29-bit | 4 | Built from the decompiled ME3000SP v3.40 handler (docs 03, 05).  Not yet tried on an inverter. |
| **SMILE5** (2) | AlphaESS SMILE5 (battery type stays as it is, e.g. M4856-P) | **500 kbit/s** | 29-bit | 4 + up to 4 optional | Built from the decompiled SMILE5 EMS (doc 08).  **Experimental** - to be bench tested. |

The bit rates are the "bridge findings" in [README.md](README.md) and [08](08-smile5-ems-bms-protocol.md):
the ME3000SP programs **250 kbit/s only for General Lithium** (500 k for every other battery type), and
the SMILE5 EMS runs its battery CAN at **500 kbit/s**.  Both use the same 29-bit message family.

Everything else is the same in every mode: the BMS is read the same way, CAN stops when the BMS data
goes stale (so the inverter fails safe), frames are checked and retried, and the MCP2515 is health-checked.

## ME3000 Pylon (unchanged)

What AntBmsToCan has always sent: see the main README's *CAN Messages* table (LEGACY and PYLON_SPEC
profiles).  Nothing about this mode changed in v3; `src/PylonCan.cpp` is untouched and the battery task
sends its frames in the same order, with the same retries, one-shot mode and 8 MHz / 500 kbit/s timing.
The inverter's `0x305` and `0x71F` (all zeros, once a second) show on *Debugging -> CAN received*.

## The 29-bit modes (ME3000 GenLi and SMILE5)

`src/LithiumCan.cpp`.  All frames are extended IDs, DLC 8, **big-endian** (high byte first).
Example values are the 22S LTO frame captured from the live system: 56.0 V, 99 %, ANT +4.3 A, 120 Ah,
cells 2.500-2.573 V, cell sensors 17/17/18/18 C (unit test `test_lithium_general_lithium_frames`).

### Sent every cycle (both 29-bit modes), in this order

**`0x18F212F3` - main** - `F8 0A F0 7C D5 00 00 18`

| Bytes | Content | Inverter's decode | Confidence |
|---|---|---|---|
| 0 | SOC, 0.4 % per count (99 % -> 248) | SOFAR `d0*4/10` %; SMILE5 `d0<<2` (0.1 %) | Proven |
| 1-2 | Pack voltage, 0.02 V per count (56.0 V -> 2800) | SOFAR `CAPREF = d1..2/5` (0.1 V); SMILE5 `d1..2<<1` (0.01 V) | Proven decode; "it's the pack voltage" inferred from both scalings agreeing |
| 3-4 | Current + 32000, 0.1 A, positive = charging | Both `(d3..4 - 32000) x 10` -> 0.01 A, the same slot the Pylon `0x356` current goes to | Proven |
| 5-6 | Zero | SOFAR stores a "decimal packed" value; meaning unknown | Unknown, sent as 0 |
| 7 | Battery type code, setting **Type code** (default 24) | Both: 3 or 13 -> 54.0 V charge limit, anything else 57.6 V.  SOFAR: 0x18 counts modules as 56 Ah | Proven decode.  24 = M4856-P is what the bench SMILE5 reports at register 0x011A |

Sent first because the inverter divides the next frame's limits by the voltage in this one.

**`0x0CF100C0` - what the battery allows** - `50 08 C0 08 C0 00 02 00`

| Bytes | Content | Inverter's decode | Confidence |
|---|---|---|---|
| 0 | Flags: `0x40` charging allowed, `0x10` discharging allowed | SOFAR: bits 7-6 = 01 sets the charge current limit from d3-4, bits 5-4 = 01 the discharge limit from d1-2 | Proven decode; "allowed" meaning inferred |
| 1-2 | Discharge power limit, W (40 A x 56.0 V = 2240) | SOFAR `d1..2 x 1000 / CAPREF` -> 0.01 A | Decode proven; **watts is inferred**: it's the only unit that makes that sum give amps |
| 3-4 | Charge power limit, W | likewise | as above |
| 5 | Zero | unknown | |
| 6 | Modules (56 Ah each), setting **Modules** (auto: 120 Ah -> 2) | SOFAR `d6 x 56` (type 0x18) compared with the capacity | Proven decode |
| 7 | Zero | unknown | |

The watts are worked out so the inverter's own sum lands on the **Charge A** / **Discharge A**
settings, rounded down (unit test `test_lithium_power_limit_round_trips_through_the_inverter_sum`).

**`0x181F17F3` - temperatures** - `01 39 01 01 3A 03 00 00`: module, lowest (C + 40), its sensor,
module, highest (C + 40), its sensor.  SOFAR reads byte 4 (the highest) as *the* battery temperature;
SMILE5 reads bytes 1 and 4.  Only connected cell sensors count (the ANT reports -40 C for an empty
socket); with none connected, the MOSFET sensor is used.

**`0x18F214F3` - alarms** - all zero.  SOFAR builds its alarm byte from bit 5 of bytes 0 and 2-6; the
meanings aren't known, and the ANT BMS protects the pack itself, so none are raised.  Stopping charging
or discharging is done with the flags in `0x0CF100C0` instead.

### SMILE5 only (each can be switched off)

| ID | Setting | Content |
|---|---|---|
| `0x181E17F3` | Extra frames | Lowest and highest cell, laid out like the temperatures: module, mV (2 bytes), cell number, module, mV, cell number.  The SMILE5 stores it; field meanings by position (doc 08). |
| `0x18F30001` | Extra frames | SOC per module, 0.4 % per count, one byte per module.  The SMILE5 reads one byte for each of its modules. |
| `0x0CF200A0` | Announce | `FF 05 02 00 01 03 01 04` - the SMILE5 sends one back whenever it receives one.  (The SOFAR sends this itself, so GenLi mode doesn't.) |
| `0x185717F3` | Debugging -> S5 status frm / val | Byte 0 drives the SMILE5's handshake state machine (`0x0CF200C0` AA / 55).  Values unknown: off by default, for experiments. |

### Who limits what

(The same, in plain English with every limit on one ladder, for whoever looks after the battery:
[battery-limits.md](battery-limits.md).)

AntBmsToCan fills one gap - it translates - and leaves each job with the device that already does it:

| | Does | Doesn't |
|---|---|---|
| **ANT BMS** | Protects the cells: opens its charge / discharge MOSFETs at its own cell and current limits | Talk to the inverter (it can't) |
| **Inverter** | Is the charger: charges at up to the current limit, then **holds the voltage limit** (constant voltage), so the current falls away as the pack fills - the taper you see.  Stops discharging at its floor (and on SOC settings) | Know anything about the cells except what it's told |
| **AntBmsToCan** | Tells the inverter what the BMS knows (SOC, voltage, current, temperatures) and your limits, once a second; stops talking when the BMS goes quiet so the inverter fails safe | Run a charge algorithm of its own |

In **ME3000 Pylon** mode the voltage the inverter holds is the CVL we send in `0x351` (57.5 V for 22 x 2.618 V),
so the taper is the ME3000SP doing exactly that.  The DVL we send (42.9 V) is raised to **45.0 V** by the
ME3000SP: its firmware clamps `0x351` DVL to 45.0-52.0 V (and CVL to 46.0-58.9 V; doc 02, which doc 04 says
the PYLON handler shares).  So all three modes have an inverter discharge floor of about 45 V.

In the **29-bit modes** there's no voltage field, and the inverter holds its own fixed 57.6 V (54.0 V for
type codes 3 and 13) instead - so it tapers the same way.  AntBmsToCan's *Charge V/cell* and *Disch
V/cell* only matter there if they are **tighter than the inverter's own**: then, as a backstop, it
refuses charge at your CVL (or discharge at your DVL), releasing 0.3 V inside.  For the 22S LTO pack
(57.596 V vs the inverter's 57.6 V; 42.9 V vs its 45.0 V floor) the backstop never acts, and the inverter
finishes its own taper undisturbed.  (Unit tests `test_lithium_no_backstop_when_limits_match_the_inverter`,
`test_lithium_charge_backstop_with_hysteresis`.)

With **Flags from BMS** on, charging is also refused while the ANT's charge MOSFET isn't on, and
discharging while its discharge MOSFET isn't on - passing the BMS's own decision on to the inverter.

## The charge voltage (57.6 V): fixed, and right for this pack

**Can it be set?**  Not over CAN.  In this protocol family the battery never sends a voltage limit -
there is no field for one, unlike Pylontech's `0x351`.  Both decompiled firmwares hard-code it:

| Battery type code (`0x18F212F3` byte 7) | ME3000SP General Lithium (doc 03) | SMILE5 (doc 08) |
|---|---|---|
| 3 or 13 | charge 54.0 V ("max" 57.0 V) | charge 54.00 V |
| anything else (24 = M4856-P) | charge 57.6 V ("max" 58.5 V) | charge 57.60 V |
| discharge | default floor 44.5 V (parameter table) | 45.00 V |

So it is "you get what you get", with exactly two choices through the type code.  The SMILE5 may have
its own battery voltage settings on its Modbus registers or in AlphaCloud; none has turned up in the
register dumps so far, and none is known that overrides these.

**What the battery can still say.**  The power limits in `0x0CF100C0` (turned into current limits by the
inverter) and the charge / discharge allowed flags.  A real AlphaESS BMS may lower its power limits near
full or in the cold; the ANT BMS doesn't do that over a link, so AntBmsToCan sends your fixed *Charge A*
/ *Discharge A*, as it does in Pylon mode.

**"Would it ignore the max as we send through?"**  We don't send a maximum voltage; there's nowhere to
put one.  What we send that the inverter does act on (proven for the SOFAR, doc 03): the charge and
discharge power limits and the allowed flags.  The SMILE5 decode (doc 08) shows it storing those same
fields; what it then does with them hasn't been traced, so the bench test is the place to find out.

**For your 22S LTO pack** the fixed numbers fall almost exactly right: 57.6 V / 22 = **2.618 V per cell**,
your CVL to the millivolt (and 16S LFP's usual 3.6 V too, which is surely why AlphaESS chose it).  The
45.0 V floor is 2.045 V per cell, a little above your 1.950 V DVL, so the AlphaESS would stop discharging
a touch earlier - the last few percent of an LTO pack.  In practice an AlphaESS stops discharging on
**SOC** first (its discharge cut-off SOC setting), using the SOC we send.

**So the 57.6 V is the inverter's charge voltage, and it is the right one for this pack.**  The inverter
holds it and tapers, as the ME3000SP does today at 57.5 V; AntBmsToCan doesn't add a taper of its own -
that would be a second charger fighting the first (see *Who limits what* above).

## What an AlphaESS battery tells the inverter about itself

Dan's SMILE-B3 (4 x M4856-P) reports this battery information over Modbus (AlphaRTU2TCP
`docs/smile-b3-survey.md`); a bare SMILE5 shows the same registers empty apart from the type it remembers:

| B3 register | B3 value | Bare SMILE5 | Where it comes from (doc 08 + this) |
|---|---|---|---|
| 0x011A battery type | 24 = M4856-P | 24 (remembered) | `0x18F212F3` byte 7 - **confirmed**: the same code |
| 0x0118 battery number | 4 | 0 | `0x0CF100C0` byte 6 (modules) - **confirmed by the next row** |
| 0x0119 capacity | 11.4 kWh | 0 | Worked out: 4 modules x 56 Ah x 51.2 V = 11.47 kWh, exactly what AlphaCloud shows |
| 0x0116 BMS version | 167 (V1.67) | 0 | Not known.  Candidates: `0x18F215F4` (8 bytes stored as they come), `0x185717F3`, `0x18F216F3` |
| 0x011B SOH | (100) | 100 | Not known |
| Module serial numbers | AlphaCloud only | - | Probably `0x18F216F3`: indexed by module (byte 1), carrying a 24-bit number and two more bytes - serials would need several frames each |

So the two things the SMILE5 already "knows" (type 24, and capacity from the module count) are exactly
the two bytes AntBmsToCan sends.  Versions, SOH and serials are probably not needed for the SMILE5 to
run - but it might refuse a battery without them, and only a real battery can tell us.

### Listening to a real one (the SMILE-B3) - last resort

Not needed for the SMILE5 bench test; only if the SMILE5 turns out to insist on something we don't send.
The definitive answer is then to listen to the SMILE-B3's own battery CAN: every frame its batteries send,
at start-up and steady state.  **Debugging -> Listen only** makes that safe: the controller (MCP2515 or
TWAI) receives everything and sends nothing - not even the acknowledgements every normal node sends - so
it can't disturb the bus.

1. On the box: *Inverter* -> SMILE5 (sets 500 kbit/s, which the SMILE5 EMS uses; if CAN received stays
   empty and the error counters climb, try ME3000 GenLi for 250 kbit/s).  Test battery off.
   *Listen only* on (header shows **L**).  **Termination jumper off** - the bus is already terminated
   at both ends.
2. Tap CAN H and CAN L of the battery-to-inverter cable (pins 4 and 5, assuming the B3 matches the
   SMILE5 - check the B3 manual first) with an RJ45 breakout or splitter.  Plug in with the box already listening.
3. Watch *Debugging -> CAN received*, `GET /api/can`, or Log level Debug on `nc AntBmsToCan.local 23`
   (every frame with its data).  Restart the B3's batteries (its power-cycle procedure) while listening
   to catch the start-up exchange - that's where identity and versions are likely sent.
4. Copy what you see into this document: which IDs, how often, and what's in them.

Listen only is never remembered: if the box restarts while tapped in, it comes back in normal mode.
With the Inverter setting at the bus's own speed and no test battery that is harmless (it sends
nothing and only adds acknowledgements), but unplug the tap before changing the Inverter setting.

## What the inverter sends back

Every frame received is kept per ID (count, age, latest data) and shown on *Debugging -> CAN received*,
`GET /api/can` and Modbus input registers 399-639.  "Inverter heard" on the CAN page is the age of the
newest one.

| Mode | Expected from the inverter |
|---|---|
| ME3000 Pylon | `0x305` and `0x71F`, all zeros, about once a second |
| ME3000 GenLi | `0x0CF200A0` `FF 05 02 00 01 03 01 04` each cycle |
| SMILE5 | `0x0CF200A0` back for each one we send; `0x0CF200C0` with byte 1 = `AA`, later `55`, during its handshake |

## Wiring to the SMILE5 (and SMILE-B3)

### What the manual says, and what we know works

The SMILE5 installation manual (section 6.6.3, "The pin definition of the communication ports") tables
every RJ45 socket on the communication board.  Two of them use the **blue pair** (pins 4 and 5), for
different things:

| Socket | 1 | 2 | 3 | **4 (blue)** | **5 (white/blue)** | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|
| **RS485** | - | - | - | **RS485_B5** | **RS485_A5** | - | - | - |
| **BMS** | - | RS485_A4 | - | **CAN1_H** | **CAN1_L** | - | RS485_B4 | - |
| GRID_CT / METER, PV_CT | - | - | RS485_A7 | - | - | RS485_B7 | - | - |
| T568B colour | white/orange | orange | white/green | blue | white/blue | green | white/brown | brown |

(The others are DRM and AUX, relay contacts.)

**On the bench SMILE5** the sockets are labelled, left to right: **DRED - METER - LAN - BMS - CAN/RS485**.
**BMS** is its own socket - the battery's - and is where AntBmsToCan plugs in: CAN H on pin 4 (blue), CAN L
on pin 5 (white/blue).  The **CAN/RS485** socket is the manual's "RS485" one: AlphaRTU2TCP and Alpha2MQTT
before it talk Modbus on its blue pair (blue = B-, white/blue = A+), exactly as the manual has it (4 = B,
5 = A).  Same pair numbers, different sockets - don't plug the battery cable into CAN/RS485.

The **SMILE-B3** has separate RJ45 sockets for CAN and RS485.  Its RS485 socket is known (5 = A+, 4 = B-,
AlphaRTU2TCP's README).  Its CAN socket's pins are unchecked - the same meter test applies (B3: last
resort only).

There is **no ground pin** on any of these sockets.  Power AntBmsToCan from something that floats (a USB
phone charger or a laptop on battery) and the bus holds it in range.  If the box is earthed some other
way and you see bus errors, ask before improvising a ground connection to the SMILE5.

### Finding the CAN pair with a meter

A two-minute check before connecting anything, to confirm the manual for this unit.  Make a test lead:
cut an old patch cable in half (or use an RJ45 breakout) and strip all eight wires.  Colours as in the
table above (T568B, the usual for UK patch leads).  Expect the BMS socket's blue pair to read ~120 ohm off
and ~0 V on.

**1. Resistance, SMILE5 fully off** (battery isolator and AC off, screen dark), nothing else plugged into
that socket.  Measure across each pair of the socket the battery normally plugs into: **4-5 (blue)**,
**2-7** (the manual's other RS485), 1-2 (orange), 3-6 (green), 7-8 (brown).

| Reading | Means |
|---|---|
| about **120 ohm** | a terminated pair.  The inverter is one end of its battery CAN bus, so the CAN pair should read this. |
| about **60 ohm** | two terminators - something else is connected.  Unplug it and measure again. |
| open, or many k-ohm | no terminator.  Usually not the CAN pair (but an RS485 pair can be terminated too, so check with step 2). |

**2. Voltage, SMILE5 on** (DC volts, between the two wires of the pair - there's no ground to measure
from):

| Reading | Means |
|---|---|
| about **0 V** (perhaps flickering a little) | **CAN**: an idle CAN pair sits with both wires at the same voltage. |
| a steady few volts (about **4.6 V** on the B3's RS485) | **RS485**: its idle state holds A above B.  Not this one. |

The pair that reads ~120 ohm off and ~0 V on is the CAN pair.  (This is also how the ME3000SP worked:
its end is terminated, and AntBmsToCan needed the MCP2515 module's jumper fitted to terminate the other.)

**3. Which wire is H.**  The manual says pin 4 (blue) on the BMS socket.  If the frames don't get
through (step 4), swap the two wires - the wrong way round does no harm, it just doesn't talk.

**4. Connect and send.**  AntBmsToCan's CANH/CANL to the pair; both unpowered, H to L should now read
about **60 ohm** (the SMILE5's 120 in parallel with the SN65HVD230 board's 120, or the MCP2515 jumper).
Power up, **Inverter -> SMILE5**, **Test battery on**: the CAN page shows **Sending 7/7** when the SMILE5
is acknowledging our frames - that proves the pair and the polarity.  *Sending!* = nobody acknowledging:
wrong pair, H and L swapped, or the SMILE5 off.  (Sitting on an RS485 pair by mistake does no damage -
the transceiver's bus pins take -4 V to +16 V and RS485 stays within 0-5 V - it just garbles any Modbus on
that pair while connected.)

### Bench topology

**Just AntBmsToCan and the SMILE5 on the cable.**  Don't join other devices into it - a CAN link like this
is one bus, end to end, terminated once at each end: the SMILE5's own terminator (found in step 1; if it
has none, fit a 120 ohm resistor across H/L at its end), and AntBmsToCan's (the SN65HVD230 board's fitted
resistor, or the MCP2515 module's jumper).  Total ~60 ohm.

**Listening in on a working system (the B3, if ever):** the box is *not* an end there - the bus already
has its two terminators - so take AntBmsToCan's terminator out (desolder or cut one end of the SN65HVD230
board's `121` resistor, or remove the MCP2515 jumper), turn Listen only on, and tap H/L in parallel.

## SMILE5 bench test plan

Goal: prove the AntBmsToCan side is robust against a real SMILE5 (bare unit, no battery, no BMS
needed), and learn what the SMILE5 does with the frames.  It may never accept a non-AlphaESS battery;
that's fine - the ME3000SP modes are unaffected either way.

Set-up: AntBmsToCan powered on the bench, CAN H/L to the CAN pair of the SMILE5's BMS socket, found and
checked with the meter first (*Finding the CAN pair with a meter* above), termination as described there.  Web panel open on a laptop;
`nc AntBmsToCan.local 23` in a terminal for the log.

1. **Test battery on** (Menu -> Debugging -> Test battery).  The header shows **T**.  Set **Cells** to 22 if
   it isn't.  Check the Battery page shows 99 %, 56.0 V.
2. **Inverter -> SMILE5.**  The CAN page shows `SMILE5 500k 29b`, **Sending 7/7**.  If it shows
   `Sending!` with fewer frames, nothing is acknowledging - check wiring and termination.
3. *Debugging -> CAN received*: expect `0CF200A0` coming back (count rising) and maybe `0CF200C0`.
   Anything else: note the IDs and data (`GET /api/can` copies nicely) - they're new information.
4. SMILE5 app / its Modbus registers (via AlphaRTU2TCP): does it report battery SOC 99 %, 56.0 V, the
   temperature, a battery present?  Vary **Test SOC**, **Test current**, **Test temp** and watch it follow.
5. Handshake experiments: **S5 status frm** on, try **S5 status val** values (start with 1, 2, 3...) and
   watch `0CF200C0` on CAN received for the AA -> 55 step.  Log what changes.
6. Robustness: leave it running for hours.  Pull the CAN plug for a minute and put it back; switch the
   SMILE5 off and on; **Pause CAN** for a minute (what does the SMILE5 do when the battery goes quiet?);
   then check *Debugging -> Counters*: cycles failed while unplugged only, no re-initialisations needed
   afterwards, **task max pass** in single-digit milliseconds, no restarts (System page, Starts).
7. Stress the rest of the box while it runs: web panel open, a WiFi scan, Home Assistant polling Modbus
   every second, an OTA upload.  CAN cycles should not fail and the task max pass should stay low.

Record findings in this file (or doc 08) - especially what the SMILE5 sends back and what it shows.
