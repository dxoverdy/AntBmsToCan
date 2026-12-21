# Hardware: the v3 board

Everything the firmware expects, pin by pin.  GPIOs are in `include/pins.h`; the panel parts (OLED
and keypad) use exactly the same GPIOs as AlphaRTU2TCP, so one panel wiring habit fits both projects.

## Parts

| Part | Notes |
|---|---|
| ESP32 dev board (ESP-WROOM-32 / 32E / 32D) | 30-pin DevKit V1 (USB-C or micro-USB) or 38-pin DevKitC style - same GPIOs, same firmware ([below](#which-esp32-board-30-pin-or-38-pin)).  A classic ESP32 only: not an S2 / S3 / C3 / C6, and not a WROVER module (it uses GPIO16/17 for its memory). |
| **SN65HVD230 CAN transceiver board** (the v3 build) | The 3.3 V board with ESD protection (`Pics/61VDr9bVHWL._AC_SL1500_.jpg.avif`): header pins printed **3.3V, GND, CAN RX, CAN TX**, a screw terminal **CANL / CANH**, and a 120 ohm resistor already fitted (marked `121`).  Works with the ESP32's own CAN controller: no 5 V, no level shifter, no SPI. |
| 10k resistor | CAN TX to 3.3V on the transceiver board - keeps the bus free while the ESP32 starts (below). |
| 2 x 3.5k resistors (1 with the ANT display) | In series in the BMS serial wires, as in the original build ([below](#ant-bms-uart2-19200-baud)). |
| *Or* MCP2515 + TJA1050 CAN module (the v2 build, still supported) | 8 MHz crystal (printed on the can; for 16 MHz change `MCP2515_CRYSTAL` in config.h).  Powered at 5 V, with a bi-directional level shifter (BSS138 type) on MISO.  See [can-hardware.md](can-hardware.md). |
| 1.3" SH1106 128x64 I2C OLED (4 pin) | Optional - the firmware runs without it.  Address 0x3C. |
| 5-way navigation module with SET and RST (7 keys + COM) | Optional.  **Get one with no VCC pin and no resistors**: keys are plain switches to COM, and the ESP32's own pull-ups are used.  A pull-up on GPIO12 stops the board starting. |
| 2 or 3 core cable to the BMS | 2 core (GND + BMS TX) with the ANT display fitted; 3 core (adds our TX) without. |
| Network cable (or twisted pair) to the inverter | CAN H / CAN L on the right pair of the inverter's BMS socket - see [inverter-modes.md](inverter-modes.md#wiring-to-the-smile5-and-smile-b3). |

**Which controller the firmware uses:** *CAN -> Controller* is **Auto** out of the box: at every start it
looks for an MCP2515 on the SPI pins and uses it if one answers, otherwise the ESP32's own controller
(TWAI) with the transceiver on GPIO4 / GPIO33.  So the new SN65HVD230 board and the old MCP2515 box both
work as flashed.  The log and the CAN page say which it picked (`TWAI` / `MCP` on the CAN page's bottom
row).  Set it to *MCP2515* or *ESP32 TWAI* to pin it down.

## Which ESP32 board: 30-pin or 38-pin

**Both work, with the same firmware and the same GPIOs.**  Every pin AntBmsToCan uses (4, 12-19, 21-23,
25-27, 32, 33) is brought out on both; the 38-pin board adds only GPIO0 (its BOOT button) and the flash
chip's pins, none of which are used.  Two things differ: **where** each pin sits along the edge, and the
name of the 5 V pin (**VIN** on the 30-pin, **5V** on the 38-pin).  Always go by the **labels printed on
the board**, not by position - USB-C versions of the 30-pin board sometimes shuffle the silkscreen
spacing, but the labels are the same.

Positions below are counted from the top, looking at the components with the USB socket at the bottom.

### 30-pin ESP32 DevKit V1 (USB-C or micro-USB)

![Complete wiring, 30-pin DevKit V1](wiring-30pin.svg)

Pin by pin: [pinout-30pin.svg](pinout-30pin.svg).

| Wire | From | To (30-pin board) | Position |
|---|---|---|---|
| Power | 5 V phone charger | the USB socket (or 5 V into **VIN**, not both) | left, 15th (bottom) |
| 3.3 V | **3V3** | SN65HVD230 3.3V, OLED VCC, the 10k pull-up | right, 15th (bottom) |
| Ground | **GND** (either) | SN65HVD230 GND, OLED GND, keypad COM, BMS GND | left 14th, right 14th |
| CAN TX | SN65HVD230 CAN TX (+ 10k to 3V3) | **D4** | right, 11th |
| CAN RX | SN65HVD230 CAN RX | **D33** | left, 7th |
| BMS TX | via 3.5k | **RX2** (GPIO16) | right, 10th |
| BMS RX | via 3.5k, only without the ANT display | **TX2** (GPIO17) | right, 9th |
| OLED SDA / SCL | OLED | **D21** / **D22** | right, 5th / right, 2nd |
| Keypad UP / DWN / LFT / RHT | keypad | **D32** / **D25** / **D26** / **D27** | left, 6th / 8th / 9th / 10th |
| Keypad MID / SET | keypad | **D14** / **D12** | left, 11th / 12th |
| Keypad RST (Back) | keypad | **D15** | right, 13th |
| Leave | | EN, VP, VN, D34, D35 (spare inputs), D13 (optional run enable), TX0, RX0, D2 | |
| MCP2515 build only | | D23, D19, D18, D5 | right, 1st, 6th, 7th, 8th |

### 38-pin ESP32 DevKitC-style board

![Complete wiring, 38-pin DevKitC-style board](wiring-38pin.svg)

Pin by pin: [pinout-38pin.svg](pinout-38pin.svg).

| Wire | From | To (38-pin board) | Position |
|---|---|---|---|
| Power | 5 V phone charger | the USB socket (or 5 V into **5V**, not both) | left, 19th (bottom) |
| 3.3 V | **3V3** | SN65HVD230 3.3V, OLED VCC, the 10k pull-up | left, 1st (top) |
| Ground | **GND** (any) | SN65HVD230 GND, OLED GND, keypad COM, BMS GND | left 14th; right 1st, 7th |
| CAN TX | SN65HVD230 CAN TX (+ 10k to 3V3) | **4** | right, 13th |
| CAN RX | SN65HVD230 CAN RX | **33** | left, 8th |
| BMS TX | via 3.5k | **16** | right, 12th |
| BMS RX | via 3.5k, only without the ANT display | **17** | right, 11th |
| OLED SDA / SCL | OLED | **21** / **22** | right, 6th / right, 3rd |
| Keypad UP / DWN / LFT / RHT | keypad | **32** / **25** / **26** / **27** | left, 7th / 9th / 10th / 11th |
| Keypad MID / SET | keypad | **14** / **12** | left, 12th / 13th |
| Keypad RST (Back) | keypad | **15** | right, 16th |
| Leave | | EN, VP, VN, 34, 35, 13 (optional run enable), TX, RX, 0, 2, and **never** SD0-SD3, CMD, CLK (the flash chip) | |
| MCP2515 build only | | 23, 19, 18, 5 | right, 2nd, 8th, 9th, 10th |

The diagrams are generated by `docs/make_pinouts.py` (boards) and `docs/make_can_diagrams.py` (CAN
details): change the pin lists there and run them again if `include/pins.h` changes.

## Why these pins (is GPIO4 a problem?)

GPIO4 has **no boot job**: the ESP32's strapping pins - the ones read at reset to decide how it boots -
are GPIO0, 2, 5, 12 and 15, and GPIO4 isn't one of them.  What it does have is a weak internal
**pull-down during reset** (Espressif's pin list: "wpd" for GPIO2, 4 and 12).  For the first fraction
of a second after a restart, before any firmware runs, it sits low - and a low on a transceiver's TX
input means "drive the bus".  That's what the 10k pull-up and the firmware's first instruction are for.

Is there a better pin?  Not really - the board is nearly full:

| GPIOs | Used for |
|---|---|
| 16, 17 | ANT BMS serial |
| 18, 19, 23, 5 | MCP2515 (kept free so either CAN option can be fitted) |
| 21, 22 | OLED |
| 32, 25, 26, 27, 14, 12, 15 | keypad (the same pins as AlphaRTU2TCP) |
| 4, 33 | TWAI CAN TX, RX |
| 13 | optional run enable |
| 2 | on-board LED (a strapping pin, also pulled low at reset - worse for CAN TX) |
| 1, 3 | USB serial |
| 34, 35, 36, 39 | spare, but **input only** - can't transmit |
| 0 | 38-pin only; the BOOT button |

The only pins that sit **high** during reset are GPIO0, 5 and 15, and all three are spoken for (BOOT,
MCP2515 CS, the Back key).  Most other pins simply float, which is no better than GPIO4's pull-down.
So a pull-up on CAN TX is the standard fix whichever pin is used.  (One alternative: swap the Back key
and CAN TX - CAN TX on GPIO15, which is high at reset, Back on GPIO4.  It would make the 10k optional, at
the cost of the keypad no longer matching AlphaRTU2TCP's wiring.  Not worth it for one resistor.)

## Wiring

### Power

| From | To |
|---|---|
| 5 V supply (or USB) | ESP32 5V/VIN |
| ESP32 3V3 | SN65HVD230 board 3V3, OLED VCC |
| GND | ESP32 GND, transceiver GND, OLED GND, keypad COM, BMS GND |

With the SN65HVD230 nothing else needs 5 V.  (The MCP2515 build adds: 5 V to the MCP2515 VCC and the
level shifter HV; 3V3 to the shifter LV; the shifter's GND.)

### CAN: SN65HVD230 board on the ESP32's own controller (the v3 build)

![SN65HVD230 board to the ESP32 and the inverter](can-sn65hvd230.svg)

| SN65HVD230 board (as printed) | ESP32 | |
|---|---|---|
| 3.3V | 3V3 | |
| GND | GND | |
| CAN TX | **GPIO4** | the ESP32 transmits on it (other boards call it CTX or TXD).  **Plus a 10k resistor from CAN TX to 3V3.** |
| CAN RX | **GPIO33** | the ESP32 receives on it (CRX / RXD) |
| CANH / CANL (screw terminal) | the inverter's BMS socket | one twisted pair: H to H, L to L.  SMILE5: its **BMS** socket, pin 4 (blue) H, pin 5 (white/blue) L |
| 120 ohm (`121`) | leave it fitted | the battery link is point to point and AntBmsToCan is one end of it |

The two-pin header beside the screw terminal looks to carry the same CANH / CANL (an alternative to the
screw terminal) rather than being a jumper - check with the meter (pin to the terminal beside it: 0 ohm)
before relying on it.  The bus, the plug's pin numbering and the meter checks: [can-bus.svg](can-bus.svg).

**Why the 10k pull-up on CAN TX:** a low on CAN TX tells the transceiver to drive the bus dominant (a
solid "0"), which blocks every device on it, the inverter included.  The firmware drives GPIO4 firmly high
as the very first thing it does, and keeps it there in safe mode and when the MCP2515 is in use.  But
firmware can only act once it's running:

- for the first fraction of a second after **every reset**, and for the **whole of a USB upload** (the
  ESP32 sits in its ROM bootloader for tens of seconds), the chip's own hardware holds GPIO4's internal
  **pull-down** on (about 45k);
- the SN65HVD230 has a weak pull-up of its own on that input (about 30 uA), but against the pull-down it
  settles somewhere around 1 V - neither a clean low (under 0.8 V) nor a clean high (over 2 V) - so the
  bus may or may not be jammed;
- the 10k outvotes the pull-down: about 2.7 V, a clean high, whatever the ESP32 is doing.

It isn't a shortage of pins with pull-ups: every ESP32 pin has its own internal pull-up, but like the
firmware, it can only be switched on once the firmware runs.  Only a resistor on the board is there from
the first instant.  (The MCP2515 module never had this problem: its CAN controller sits between the ESP32
and the transceiver and holds the bus free on its own.)

**Checks before connecting to the inverter** (multimeter, board unpowered): CANH to CANL about 120 ohm
(its resistor).  Powered and running, nothing on the bus: CANH and CANL each about 2.3 V to GND, and
under 0.1 V between them.

The SN65HVD230 is a 3.3 V part, but the CAN bus it makes is the same ISO 11898 bus as the 5 V chips' - it
talks to the SOFAR's and the SMILE5's 5 V transceivers as an equal.  Details, and the other boards
(TJA1051, TJA1057, which need 5 V): [can-hardware.md](can-hardware.md#the-transceiver-which-ones-need-5-v).

### Or: the MCP2515 CAN module (VSPI) - the v2 build

| MCP2515 pin | ESP32 | Via |
|---|---|---|
| VCC | 5 V | |
| GND | GND | |
| CS | GPIO5 | direct (or a 74AHCT125, see can-hardware.md) |
| SO (MISO) | GPIO19 | **level shifter HV1 -> LV1** |
| SI (MOSI) | GPIO23 | direct (or 74AHCT125) |
| SCK | GPIO18 | direct (or 74AHCT125) |
| INT | not connected | (was GPIO26 in older builds; that's now the LEFT key) |
| CAN H / CAN L | the inverter's BMS socket | twisted pair |
| J1 / termination jumper | **fitted** | the link is point to point, so both ends terminate |

The TJA1050 needs 4.75-5.25 V.  From USB, a dev board's 5V pin can sit near 4.7 V (it's behind a
diode); a proper 5 V supply on the 5V pin is better for a permanent install.

### Or: a 5 V NXP transceiver board (CJMCU-1051 and similar)

Same as the SN65HVD230 (GPIO4 / GPIO33, Controller on Auto or ESP32 TWAI), except VCC is **5 V** and TX
and RX (CTX / CRX on a CJMCU-1051) go through the level shifter, because those boards run their logic at 5 V.  See
[can-hardware.md](can-hardware.md#your-two-boards).

### ANT BMS (UART2, 19200 baud)

| BMS | ESP32 |
|---|---|
| GND | GND |
| TX (BMS sends) | **3.5k resistor in series**, then GPIO16 (RX2) |
| RX (BMS listens) | **3.5k resistor in series**, then GPIO17 (TX2) - **only without the ANT display**; with the display, leave it off and set *BMS link -> Ask the BMS* off (or leave it: with nothing wired, asking does nothing) |

**Why the 3.5k resistors?**  Listening to a serial line should, in principle, be invisible: one more
input hanging on the wire.  In 2023 it only worked reliably with a resistor in series, and these are the
usual reasons a bare tap fails and a series resistor fixes it (which one applied here wasn't recorded):

1. **The ESP32 unpowered, or powering up, while wired to the BMS.**  Every ESP32 pin has a tiny protection
   diode up to its 3.3 V supply.  With the ESP32 off, the BMS's TX line tries to power the whole ESP32
   through that diode and is dragged down so far that the display stops understanding it too.  The 3.5k
   limits that to a trickle, so the line stays healthy whatever state the ESP32 is in.
2. **A 5 V serial line.**  The ESP32's pins are 3.3 V; a 5 V signal pushes current through the same diode,
   loading the line and stressing the pin.  Through 3.5k it's under half a milliamp - harmless - and the
   pin still reads a clean "1".
3. **Noise on the cable.**  A metre of unscreened wire past an inverter picks up switching spikes.  The
   resistor and the pin's own tiny capacitance make a gentle filter that takes the edge off them; at
   19200 baud each bit lasts 52 us, so it costs nothing in signal.
4. **Two grounds** (BMS negative and the ESP32's supply).  If they sit at slightly different voltages,
   current tries to flow through the signal pins; the resistor caps it.

On GPIO17 (our transmit line, only without the display) it also limits the current if both ends ever
drive the wire against each other - e.g. a display plugged back in while AntBmsToCan is still wired as
the display.

To see which it was: with nothing connected, measure the BMS's TX pin against its GND while it's sending.
Close to 5 V points to reason 2; about 3.3 V to 1 or 3.  Either way keep them: they cost nothing, have
worked since 2023, and protect both ends.  With the ANT display fitted, tap its cable's GND and TX
cores (2-core cable); without it, AntBmsToCan stands in for the display (3-core cable, GND, TX, RX).

### OLED (I2C)

| OLED | ESP32 |
|---|---|
| VCC | 3V3 |
| GND | GND |
| SDA | GPIO21 |
| SCL | GPIO22 |

### Keypad (5-way + SET + RST, every key a switch to COM)

| Key | ESP32 | |
|---|---|---|
| COM | GND | |
| UP | GPIO32 | |
| DOWN | GPIO25 | |
| LEFT | GPIO26 | |
| RIGHT | GPIO27 | |
| MID (press) | GPIO14 | |
| SET | GPIO12 | strapping pin: switch to GND only, never a pull-up |
| RST | GPIO15 | used as BACK.  **Not** to the ESP32's EN pin. |

### Optional

| Signal | ESP32 | |
|---|---|---|
| Run enable | GPIO13 | Only used with *BMS link -> Enable pin* on: BMS and CAN run while it's held at 3.3 V (the old shorting pin).  Pulled down inside. |
| Status LED | GPIO2 | The dev board's blue LED: toggles on every valid BMS frame. |

GPIO4 / GPIO33: the TWAI pins (GPIO4 is driven high when the MCP2515 is used).  Spare: input-only GPIO34/35/36/39.

## Pins that changed since v2

- **MCP2515 INT** is no longer listed (GPIO26 is the LEFT key).  It was never used; just leave it off.
- Everything else (SPI, UART2, shorting pin 13, LED 2) is where it was, so a v2 board runs v3 as is -
  it just has no screen or keys, and the web panel does everything they do.

## First power-up checklist

1. USB only, nothing else connected: flash (`pio run -e esp32 -t upload`), open the monitor
   (`pio device monitor`).  Expect `Battery task started`, `CAN controller (Auto): no MCP2515 answering -
   using ESP32 TWAI`, `TWAI: started at 500 kbit/s, one shot`, and the OLED showing the Battery page with
   "No BMS data yet".  (With an MCP2515 fitted: `found an MCP2515` and `MCP2515: started...`.)
2. Press each key: the menu should move.  (If the board won't start with the keypad fitted, the module
   has a pull-up on SET/GPIO12 - see Parts.)
3. Menu -> Debugging -> Test battery -> On: the Battery page fills in (T in the header).  With nothing
   on the CAN bus, the CAN page shows *Sending!* with 0 frames acknowledged and `TWAI TX128` or so on the
   bottom row - expected, nobody is there to acknowledge them (a lone node's error count stops at 128).
4. Connect to the inverter (or the SMILE5 for bench testing, [inverter-modes.md](inverter-modes.md)) -
   after finding the right pair of its socket with a meter
   ([how](inverter-modes.md#finding-the-can-pair-with-a-meter)).
