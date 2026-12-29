# CAN hardware: a sense check, and the alternatives

AntBmsToCan uses the common blue **MCP2515 + TJA1050** module (8 MHz crystal) on the ESP32's SPI bus,
powered at 5 V, with one channel of a BSS138-style level shifter bringing MISO back down to 3.3 V, and
the **MCP_CAN** library.  It has run on the live ME3000SP since 2023 without a CAN fault, and it stays
supported.  This page checks that design against the datasheets and records the better options -
one of which, an **SN65HVD230 board on the ESP32's own CAN controller**, is what the v3 board is built
with (see *Recommendation* at the end).

Sources: Microchip MCP2515 data sheet DS20001801J (table 13-1 DC characteristics, table 13-6 SPI
timing); NXP TJA1050 product data sheet (2003) and product page (lifecycle); NXP TJA1051 product data
sheet rev. 9 (2017).

## Is "5 V on the CAN side" the CAN spec?

Not quite.  ISO 11898-2 (high-speed CAN) specifies the **bus**: the voltages on CAN H and CAN L, the
120 ohm termination, timing.  It doesn't say what voltage the transceiver chip runs on.  A 5 V
transceiver such as the TJA1050 drives a dominant bit to about 2 V differential (CAN H ~3.5 V, CAN L
~1.5 V); 3.3 V transceivers such as the TI SN65HVD230 or TCAN334 drive a slightly smaller but fully
compliant differential, and receivers on both sides switch at ~0.9 V.  3.3 V and 5 V nodes share a bus
happily.  The reasons the MCP2515 module worked first time and some cheap 3.3 V boards didn't were
module quality (clones, missing or fixed termination) and libraries - not the 3.3 V.

The TJA1050 **does** need 5 V itself: its data sheet allows 4.75-5.25 V only.  Note that a dev board's
"5V" pin fed from USB is VBUS through a diode, often around 4.7 V - slightly under.  A proper 5 V supply
into the 5V pin avoids that.

## Your current design, against the data sheets

| Signal | Direction | Levels | Verdict |
|---|---|---|---|
| MISO (SO) | MCP2515 -> ESP32 | MCP2515 at 5 V drives ~5 V; ESP32 inputs are 3.3 V only | **Shifter needed - you have one.**  Correct. |
| SCK, MOSI (SI), CS | ESP32 -> MCP2515 | ESP32 drives ~3.3 V; MCP2515 needs **at least 0.7 x VDD = 3.5 V** to see a high when it runs at 5 V | **Out of spec, works in practice.**  3.3 V is below the guaranteed threshold, so there's no margin (temperature, a weak 3.3 V rail, a different batch of chips).  It has worked for years on your hardware, so this is a "fix on the next build", not an emergency. |
| TXCAN / RXCAN | MCP2515 <-> TJA1050 | both at 5 V on the module | Fine. |
| INT | MCP2515 -> ESP32 | 5 V | Not used, not wired (it was listed on GPIO26, now the LEFT key). |

Two smaller points:

- **SPI speed.**  The MCP_CAN library runs SPI at 10 MHz, the MCP2515's maximum.  MISO passes through a
  BSS138 shifter whose rising edge is set by a ~10 k pull-up, which at 10 MHz leaves little margin.  It
  works on your boards; if a build ever shows `MCP2515: initialisation failed` or random re-inits, this
  is the first suspect (shorter wires to the shifter help).
- **TJA1050 is End of Life** at NXP.  Modules will keep turning up for years (mostly clones), but the
  NXP successor family is the TJA1051 / TJA1057.

## Fixing the levels on the next build (keeps MCP2515 + MCP_CAN)

Any one of these:

1. **A one-way 3.3 V -> 5 V buffer for SCK, MOSI and CS**: a 74AHCT125 (or 74HCT125) powered at 5 V has
   TTL-level inputs (high from 2 V), so 3.3 V drives it properly, and it's fast enough for 10 MHz.  Keep
   the BSS138 channel for MISO.  Cheap, simple, no firmware change.
   (Don't route SCK through spare BSS138 channels instead: their slow rising edge at 10 MHz is worse
   than the problem it fixes.)
2. **Run the MCP2515 at 3.3 V** (it's rated 2.7-5.5 V) and only the TJA1050 at 5 V: then SPI is 3.3 V
   both ways and no shifter is needed at all.  It means cutting the module's 5 V trace to the MCP2515
   and feeding it 3.3 V, and the TJA1050's RXD output (5 V) needs a divider into the MCP2515's RXCAN
   (whose maximum is VDD + 1 V = 4.3 V).  Fiddly on a module; easy on your own board.
3. Buy MCP2515 modules made for 3.3 V logic (e.g. with an MCP2562 or TJA1051T/3 transceiver, which
   have a separate logic-supply pin).  Same library, same code.

## The better design: the ESP32's own CAN controller (TWAI)

The ESP32 has a CAN 2.0B controller built in (Espressif call it TWAI).  It needs only a transceiver -
no SPI, no MCP2515, no crystal question, no level shifting if the transceiver has 3.3 V logic:

| Transceiver | Supply | Logic | Notes |
|---|---|---|---|
| **NXP TJA1051T/3** (or TJA1057GT/3) | 5 V (4.5-5.5 V) | **VIO pin: 2.8-5.5 V** - tie to 3.3 V | The "5 V on the bus, 3.3 V to the ESP32" part you were after.  Active, automotive grade.  Small breakout boards exist. |
| Microchip **MCP2562** | 5 V | VIO pin, 1.8-5.5 V | Same idea. |
| TI **SN65HVD230 / 231 / 232**, **TCAN334** | 3.3 V | 3.3 V | ISO 11898-2 compliant, interoperate with 5 V nodes.  Buy a known-good board (e.g. Waveshare's) - the cheapest clones are where the bad reputation comes from.  Check whether it has a 120 ohm resistor fitted. |

Wiring: transceiver TXD to any ESP32 GPIO (TWAI TX), RXD to another (TWAI RX), power, CAN H/L.  Two
wires instead of five, and the pins free up.

What you gain:
- The controller sits inside the ESP32: frames are queued by hardware with interrupts, no SPI polling,
  no separate chip that can be reset by a glitch and lose its settings (the health check exists for that).
- Proper error handling: error counters, error-passive and bus-off states with a recovery routine.
- Hardware acceptance filters, if ever wanted.
- 250 k and 500 k (and others) set exactly from the ESP32's 80 MHz APB clock.

What to watch:
- Old ESP32 silicon (revision 0/1) has TWAI errata that ESP-IDF works around; the ESP32-WROOM-32E on
  current dev boards is revision 3, which is fine.
- One-shot sending exists (the `ss` single-shot flag on each `twai_message_t`), so AntBmsToCan's
  "try once, check, retry" approach carries over - and does: see below.

Libraries:
- **ESP-IDF's own TWAI driver** (`driver/twai.h`), included with the Arduino core - no third-party
  library at all.  The best-supported option.
- **ACAN_ESP32** (Pierre Molinaro) - an Arduino-style wrapper with good documentation.
- (The old Sandeep Mistry "CAN" library is unmaintained; avoid.)

If staying with an MCP2515, **ACAN2515** (Pierre Molinaro) is the better-engineered library:
interrupt-driven receive and send buffers, bit timing worked out for any crystal and bit rate (and it
tells you the sample point), ESP32 support.  **autowp/arduino-mcp2515** is a lighter alternative.
MCP_CAN works and is proven here; that's why it stays.

## Using the ESP32's own controller: now an option

**CAN -> Controller** (restart to apply): **Auto** (the default), **MCP2515** or **ESP32 TWAI**.  Auto
looks for an MCP2515 at every start (it resets it and reads two test patterns back over SPI) and uses
it if one answers, otherwise TWAI - so the v3 board (SN65HVD230) and the v2 box (MCP2515) both run the same
firmware with no setting to change.  Only one controller is ever started.
Everything else - the inverter modes, retries, the panel, web, Modbus - is the same either way
(`src/CanBus.cpp` holds both).  The TWAI side uses **ESP-IDF's own TWAI driver** (`driver/twai.h`),
which comes with the Arduino core: no third-party library, the ESP32 errata workarounds are switched on
in the core's build, and it is the most-used, best-tested CAN code there is for the ESP32.  (The
newer "node" TWAI API in ESP-IDF 5.5 is too new to bet on; the Sandeep Mistry library is the one to avoid.)

*Why did the Sandeep Mistry library exist at all?*  It came first: written around 2017-18, before
Espressif shipped a CAN driver (ESP-IDF's "CAN" driver arrived in 2019 and became "TWAI" in 2020), and it
gave Arduino users one familiar API (`CAN.begin(500E3)`, `beginPacket`...) for both the MCP2515 and the
ESP32.  It talks to the ESP32's CAN registers directly, so it never picked up the errata workarounds or
the clock change in later chips, and it hasn't been maintained since.  Today the official driver is
simply the better tool.

How it behaves, to match the MCP2515: each frame is sent **once** and the driver reports whether it got
onto the bus and was acknowledged; AntBmsToCan retries it (*Attempts*), and a frame that gets no result
in 20 ms is cancelled so it can never go out late.  The *One-shot* setting doesn't apply (always one
shot).  If the controller goes **bus-off** the health check starts the recovery and restarts it.

### The transceiver: which ones need 5 V

The software doesn't care which transceiver is fitted.  The wiring does:

| Transceiver | VCC (bus side) | Logic levels | Wiring to the ESP32 |
|---|---|---|---|
| NXP **TJA1050**, **TJA1051T** (no "/3"), **TJA1057T** (no "/3"), and boards with only one VCC pin | **5 V** (4.5-5.5 V; below ~3.5-4.3 V the chip switches itself off the bus) | **5 V** (TXD needs 0.7 x VCC = 3.5 V; RXD drives 5 V) | Both TX and RX through the level shifter (two spare channels of the 4-channel one).  At 500 kbit/s a BSS138 shifter is plenty fast. |
| NXP **TJA1051T/3**, **TJA1057GT/3** with its **VIO** pin wired to 3.3 V | 5 V | 3.3 V (VIO 2.8-5.5 V) | Direct: TX and RX straight to the ESP32 |
| TI **SN65HVD230/231/232**, **TCAN334** | 3.3 V | 3.3 V | Direct, and no 5 V needed at all |

So: **the NXP chips always need 5 V on VCC** - that's how they make a full-strength bus signal.  Only
the logic side can be 3.3 V, and only on the "/3" variants with the VIO pin brought out.  A board that
needs no 5 V at all needs a TI-style 3.3 V transceiver.

### SN65HVD230 boards (the 3.3 V option - what the v3 board uses)

The small boards sold as "SN65HVD230 CAN transceiver module" (often two or three for a few pounds, pins
3.3V, GND, CAN TX, CAN RX - or CTX, CRX on some - and CANH, CANL) are the simplest way to use TWAI, and the v3 board is built with one (the
one with ESD protection, `Pics/61VDr9bVHWL._AC_SL1500_.jpg.avif`).  Wiring: [hardware.md](hardware.md#can-sn65hvd230-board-on-the-esp32s-own-controller-the-v3-build).

- **3.3 V only**: 3.3V to the ESP32's 3V3, CAN TX to GPIO4, CAN RX to GPIO33, CANH, CANL.  No 5 V, no shifter.
  The SN65HVD230 is ISO 11898-2 compliant and works with 5 V transceivers on the other end (the SOFAR's,
  the SMILE5's).
- **Termination**: there's no jumper because the 120 ohm resistor is usually **soldered on permanently**
  (an SMD resistor marked `121` near the CANH/CANL pins).  Check: powered off, measure CANH to CANL - about
  120 ohm means it's there.  AntBmsToCan is an end of the battery link, so that's what you want.  Only if
  the board is used to listen in on a working bus (middle of the bus, not an end) does the resistor
  need removing (desolder it, or cut one end).
- The chip's Rs pin (8) chooses high-speed or slope-control mode.  These boards are sold and used at up to
  1 Mbit/s as they come, so 250 / 500 kbit/s needs nothing.
- **A 10k pull-up from CAN TX to 3V3.**  The ESP32 pulls GPIO4 low (about 45k) at every reset and through
  a USB upload, before any firmware runs; the SN65HVD230's own pull-up on its TX input is weak (about
  30 uA, TI data sheet SLOS346) and only gets the pin to around 1 V against it - undefined, so the bus may
  be held dominant (jammed).  The firmware drives GPIO4 high first thing; the 10k covers the time before
  that.  It's a penny.  (The MCP2515 module never had this problem.)

### A 3.3 V transceiver on a bus of 5 V ones: how that works

There is no "5 V" on a CAN bus.  A transceiver's supply (5 V or 3.3 V) only sets the levels on its own
logic side (TX / RX, towards the ESP32 or MCP2515).  The two bus wires are defined by ISO 11898-2, and
every compliant transceiver meets the same rules there.

The bus signals with the **difference** between CANH and CANL, not with 0 V and 5 V:

| Bus state | Meaning | 5 V transceiver (SOFAR, SMILE5, MCP2515 boards) | SN65HVD230 at 3.3 V |
|---|---|---|---|
| Recessive (idle, a "1") | nobody driving: both wires float to the middle | H = L = about 2.5 V, difference about 0 V | H = L = about 2.3 V, difference about 0 V |
| Dominant (a "0") | someone pulls H up and L down | H about 3.5 V, L about 1.5 V, difference about 2 V | H about 2.9 V, L about 0.8 V, difference about 2 V |

Every receiver, whatever its supply, decides from the difference alone: more than about **0.9 V** is
dominant, less than about **0.5 V** is recessive.  Both kinds drive at least **1.5 V** when dominant (the
standard's minimum), so the inverter hears the SN65HVD230 exactly as it would a 5 V transceiver, and the
other way round.

The 5 V nodes' wires sitting a little higher (2.5 V, 3.5 V) doesn't hurt the 3.3 V chip: its bus pins
aren't tied to its 3.3 V supply.  It reads the bus correctly with each wire anywhere from **-2 V to +7 V**
(the common-mode range) and survives **-4 V to +16 V**.  The small difference at idle (2.3 V vs 2.5 V) just
lets a tiny current flow through the termination; the standard expects it.  (TI SN65HVD230 data sheet,
SLOS346, which also states it interoperates with 5 V CAN transceivers.)

**Where 5 V does matter is the logic side**: an NXP TJA1050 / 1051 needs 5 V to run, and on a single-supply
board its RX then puts 5 V into a 3.3 V ESP32 - hence the shifters described above.  The SN65HVD230 runs on
3.3 V, so its TX and RX are 3.3 V and connect straight to the ESP32.

**The one thing to keep in mind is ground.**  The SMILE5's BMS socket has no ground pin, so the two ends'
grounds are only loosely related (usually through the battery and inverter).  The -2 V to +7 V window
allows several volts of difference.  To check, with the inverter on and nothing of ours connected: CANH to
CANL should read about **0 V** at idle, and, if you can reach the inverter's ground, CANH and CANL each
about **2.5 V** to it.

### Your two boards

**CJMCU-1051** (pins VCC, GND, CTX, CRX, CANH, CANL; chip NXP TJA1051):
- It has one VCC pin, so the chip's logic runs at whatever VCC is.  Feed VCC **5 V**.
- Pin 5 of the chip is VIO on a TJA1051T/3, unused on a plain TJA1051T.  On CJMCU-1051 boards it is
  usually tied to VCC either way, so treat the board as **5 V logic**.
- Wire: VCC 5 V, GND, **CTX <- level shifter <- GPIO4**, **CRX -> level shifter -> GPIO33**, CANH, CANL.
  ("CTX" means "connect to the controller's TX".)
- If the chip's second marking line says **T/3**, you could instead lift pin 5 off its pad and wire it to
  3.3 V - then CTX/CRX go straight to the ESP32.  Fiddly; the shifter is easier.

**The board with VCC, TX, RX, GND** (tiny NXP chip marked "A1056/8 ... /G"): the marking isn't one
NXP publishes, but the "/G" suggests a TJA1057G-family part.  Every chip in that family needs 5 V on VCC
too.  Wire it the same as the CJMCU-1051 (5 V, TX and RX through the shifter), unless the test below
shows 3.3 V logic.

**A one-minute test for any transceiver board** (multimeter, nothing else connected): power VCC from
5 V and GND, leave TX unconnected (it has an internal pull-up), and measure RX to GND.  RX sits high when
the bus is idle, so ~5 V = 5 V logic (use the shifter on TX and RX); ~3.3 V = 3.3 V logic (connect
directly).  Then, powered off, measure the resistance between CANH and CANL: ~120 ohm means a
terminating resistor is fitted; open means it isn't (add 120 ohm if this board is at one end of the bus).

**Why they probably didn't work two years ago** - any of these would do it:
1. **Powered from 3.3 V.**  The NXP chips turn themselves off below ~3.5-4.3 V (undervoltage detection).
   They look dead, with no error anywhere.
2. **The library.**  The Arduino "CAN" library by Sandeep Mistry, the usual suggestion then, is
   unmaintained, and on newer ESP32 chips it runs the bus at **half the speed you ask for** (a clock
   divider bit it doesn't know about) - people report needing to ask for 1 Mbit/s to talk at 500 kbit/s.
   The ESP-IDF driver used now is Espressif's own and sets the timing correctly.
3. **TX and RX the wrong way round** - CTX goes to the ESP32's TX pin.
4. **No termination**, or the wrong bit rate.

### Trying one

1. Wire it as in [hardware.md](hardware.md) (SN65HVD230: 3V3, GPIO4 TX, GPIO33 RX, no shifter; a 5 V NXP
   board: 5 V, TX and RX through the shifter).  If an MCP2515 is also fitted, unplug it or set
   Controller to ESP32 TWAI - Auto prefers an MCP2515 when it finds one.
2. Controller on Auto (the default) or ESP32 TWAI, restart.  The log says `CAN controller (Auto): no
   MCP2515 answering - using ESP32 TWAI` and `TWAI: started at 500 kbit/s, one shot`.
3. With nothing on the bus: Debugging -> Test battery on.  The CAN page reads `TWAI TX.. RX..` and
   `Sending!` with 0 frames acknowledged - right, as nobody is there to acknowledge.  TX errors climb to
   128 and stop (error-passive); that is normal for a lone node.
4. On the inverter (or the SMILE5): `Sending 6/6` (or 7/7), and the inverter's frames on CAN received.
5. Back to the MCP2515 any time: fit it (Auto finds it) or set Controller -> MCP2515, restart.

## Recommendation

- **The v3 board:** an **SN65HVD230 board on the ESP32's own controller** (TWAI) - 3.3 V throughout, no
  5 V rail, no level shifter, no SPI wiring, termination already fitted.  Add the 10k pull-up on CTX.
- **The live ME3000SP box** keeps its MCP2515 module: v3 finds it (Auto) and drives it exactly as v2 did.
  It can move to an SN65HVD230 later, once the new board has proved itself on the bench.
- The MCP2515 code stays maintained, and this document stays current for it: the level fix (option 1
  above) if another MCP2515 board is ever built.
- A TJA1051T/3 (or TJA1057GT/3) breakout with its VIO pin on 3.3 V is the other good transceiver choice:
  5 V on the bus, 3.3 V to the ESP32.  Not needed now.

## Bit timing, for reference

| Mode | MCP2515 (8 MHz, MCP_CAN) | ESP32 TWAI (ESP-IDF presets) | Other end |
|---|---|---|---|
| 500 kbit/s | 8 time quanta, sample point 75 %, triple sampling | 20 tq, sample point 80 % | SMILE5: 12 tq, sample point 67 % (doc 08) |
| 250 kbit/s | 16 time quanta, sample point 75 %, triple sampling, SJW 3 | 20 tq, sample point 80 % | ME3000SP LPC176x CAN2 |

Different sample points on the two ends only matter on long cables; the battery link is a metre or two.
