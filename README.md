# AntBmsToCan
## An ESP32 and CAN transceiver based DIY project to enable CAN-bus comms between inverters and DIY solar batteries which use AntBMS.

The project needs very little soldering, making use of off-the-shelf components and jumper wires to do most of the heavy lifting.  That said, if you are making your own solar battery the chances are you are not adverse to soldering anyway.  The project makes use of robust and reliable components in order to ensure solid communication between the BMS and the inverter.  It has been running continually on a SOFAR ME3000SP since late 2023 without a hiccup.

It's designed to run on an ESP32 microcontroller with a small amount of supporting components.  Estimated cost to build is around £15, plus a few pounds for the optional screen and keypad.

The project was born out of the fact that trying to get a DIY battery to work smartly with an inverter is essentially impossible.  The bulk have no choice but to rely on Lead Acid settings with voltages, currents and what not set with tolerances to best guess when full and empty.  The project works by hooking into the data which is sent between the AntBMS and its optional display.  It packages up the data in a format suitable for CAN communications and fires it along the CAN line to the inverter.  It is a relatively simple (in the grand scheme of things) premise but works to good effect.  You don't need the optional AntBMS display for this to work.

Version 3 adds, without touching what goes to the inverter by default:

- **A front panel**: a 1.3" OLED and a 5-way keypad.  Battery, cells, BMS, CAN, network and system pages, and a menu to change **every setting** on the spot, each with its explanation on screen.
- **A choice of inverter on the panel**: SOFAR ME3000SP (Pylontech, as always), SOFAR ME3000SP "General Lithium", or AlphaESS **SMILE5** (experimental).
- **A web panel**: the live screen with clickable keys, every setting with its explanation, WiFi set-up and firmware upload - plus a JSON API.
- **Modbus TCP** on port 502: every BMS reading, every cell, the CAN frames and counters, and every setting, for Home Assistant.
- **Remote debugging**: a network log (`nc AntBmsToCan.local 23`), over-the-air updates, a test battery for bench testing, live CAN monitors, crash-safe mode.
- **A choice of CAN hardware, found automatically**: a 3.3 V SN65HVD230 transceiver board on the ESP32's own CAN controller (what the v3 board uses: no 5 V, no level shifter), or the proven MCP2515 module of the original build.  The firmware looks for an MCP2515 at start-up and uses whichever is fitted.
- **The battery side runs in its own task**, so nothing the screen, WiFi, web, Modbus or an update does can hold up the BMS or CAN.  MQTT has gone: it could block.

This project extends a heavy thanks to the work done by the following talented individuals:
- [JuWorkshop - AntBms-to-Ve.Can-Victron-Venus](https://github.com/JuWorkshop/AntBms-to-Ve.Can-Victron-Venus)
- [Sebastian Muszynski - ESPhome Ant BMS](https://github.com/syssi/esphome-ant-bms)
- [SetFireLabs - Pylontech CAN reading/replication](https://www.setfirelabs.com/green-energy/pylontech-can-reading-can-replication)

### Inverters
| Inverter | Set its battery type to | AntBmsToCan *Inverter* setting | Status |
|---|---|---|---|
| SOFAR ME3000SP (and other SOFARs) | PYLON | ME3000 Pylon (default) | Proven since 2023 |
| SOFAR ME3000SP | General Lithium | ME3000 GenLi | New: SOFAR's own 29-bit protocol, 250 kbit/s |
| AlphaESS SMILE5 | (as it is) | SMILE5 | New, experimental: 29-bit, 500 kbit/s |

*Other makes and models will likely work too in Pylon mode, as BMS CAN-bus is largely an adopted standard specification originally devised by Pylontech.  Be sure to let me know if yours needs adding!*  Every frame of every mode: [docs/inverter-modes.md](docs/inverter-modes.md).

<a href="Pics\IMG_1452.JPG" target="_new"><img src="Pics\IMG_1452.JPG" alt="Assembled" width="500"/></a>

I will endeavour to help if you get stuck.  Try email or [Facebook](https://www.facebook.com/mydan100/).

Enjoy.

Daniel Young 2023-26 [daniel@mydan.com](daniel@mydan.com)


# How It Works

## Listening to the BMS
The ANT BMS sends a 140 byte status frame whenever it is asked for one, normally by its display.  AntBmsToCan feeds every byte it hears into a parser which never waits for data: it looks for the frame header (`AA 55 AA FF`), collects the rest of the frame, and then validates it:

- the checksum must be correct, and
- the number of cells reported must match the **Cells** setting.  This stops a corrupt frame from changing the charge/discharge voltages sent to the inverter, because those voltages scale with the cell count.

A frame that passes both checks becomes the "latest status".  It doesn't matter who asked for the frame (the display, or AntBmsToCan when there is no display), so it works the same either way.

## Talking to the inverter
Separately, once a second (the interval the Pylontech protocol specifies), the latest status is turned into a set of CAN messages for the chosen inverter and sent.

- **If no valid frame has been received for 10 seconds** (*Stale after*), AntBmsToCan **stops sending**.  The inverter then falls back to its own "lost the BMS" handling rather than charging or discharging on stale numbers.  (In the two 29-bit modes it first sends 7 cycles saying "nothing allowed", 0 W, so those inverters ramp their limits to 0 rather than keeping the last ones; ME3000 Pylon goes silent straight away, as it always has.)
- Each CAN message is checked after sending (did it actually get onto the bus and acknowledged?) and retried up to 3 times.  A failed message doesn't stop the others from being sent.
- Every 5 seconds the CAN controller is checked to make sure it is still configured correctly (e.g. after a power glitch) and is re-initialised if not.  With the ESP32's own TWAI controller, a cycle in which every message failed also starts bus-off recovery straight away.
- A watchdog restarts the ESP32 if the battery side ever stalls for 8 seconds.

Everything the inverter sends (a SOFAR's `0x305` once a second, for example) is received, counted and kept per ID, for the panel, the web and Modbus.

## Nothing else can get in the way
The BMS and CAN work runs in its own FreeRTOS task ("battery") at a higher priority than everything else, and it starts before WiFi does.  The panel, WiFi, the web panel, Modbus TCP, the network log and OTA updates all run in the main loop and only ever read copies of the battery task's data.  A WiFi scan, a slow browser, Home Assistant polling or a firmware upload can't delay a CAN cycle; the *task max pass* figure (System page, Counters, Modbus) shows the longest the battery task has ever taken over one pass, typically a few milliseconds.  The battery side doesn't need WiFi at all.

## CAN Messages (ME3000 Pylon)
All messages are standard (11 bit) IDs at 500 kbps.  Multi-byte values are little endian (low byte first).  The Pylontech specification is [here](Pics/pylon-bms-protocol-can-can-20161103.pdf).  The 29-bit modes are in [docs/inverter-modes.md](docs/inverter-modes.md).

There are two profiles, chosen with the **Pylon profile** setting:
- `LEGACY` (default): byte for byte what AntBmsToCan has sent since 2023, quirks and all.  Proven on a SOFAR ME3000SP.  A unit test (`pio test -e native`) checks the bytes below never change.
- `PYLON_SPEC`: follows the Pylontech document.  **Not tried on an inverter, and not harmless:** its `PYLON` name (0x35E) and `PN` (0x359) make the ME3000SP detect a different battery (code 1 rather than the 4 LEGACY gives), and it may then load that battery's defaults (53.2 V charge).  See docs/inverter-modes.md, *Cross-checked against both firmwares*.

Example values are from a real 22S LTO frame: 56.0 V, 99% SOC, ANT current +4.3 A, both MOSFETs on.  The temperatures are MOSFET 20 °C and cell sensors 17/17/18/18 °C.

| ID | Contents | LEGACY | PYLON_SPEC |
|---|---|---|---|
| 0x351 | Charge voltage limit (0.1 V), charge current limit (0.1 A), discharge current limit (0.1 A), discharge voltage limit (0.1 V) | `3F 02 90 01 90 01 AD 01`<br>57.5 V, 40 A, 40 A, 42.9 V | Same |
| 0x355 | SOC (%), SOH (%), SOC × 10 | `63 00 64 00 DE 03 00 00` | Same |
| 0x356 | Voltage (0.01 V), current (0.1 A, positive = charging), temperature (0.1 °C) | `E0 15 D5 FF C8 00 00 00`<br>Temperature is the BMS **MOSFET** | `E0 15 D5 FF B4 00`<br>Temperature is the **hottest connected cell sensor** (falls back to the MOSFET) |
| 0x359 | Protection flags, alarm flags, pack count, `'P'`, `'N'` | `00 00 00 00 00 00 00 00` | `00 00 00 00 01 50 4E` |
| 0x35C | Bit 7 charge enable, bit 6 discharge enable | `00 00 00 00 00 00 00 00`<br>(read literally: both disabled, which the SOFAR ignores) | `C0 00` both enabled.  With **Flags from BMS**, each bit follows its BMS MOSFET |
| 0x35E | Manufacturer name | `PYLOYLON` (a long standing quirk) | `PYLON   ` |

Don't try `PYLON_SPEC` on a live system until it has been bench tested.  If you do try it, watch the inverter and its battery settings, and go back to `LEGACY` if anything changes.  The ME3000SP doesn't read 0x35C at all, so **Flags from BMS** has no effect on it in this mode.

### Current sign
The inverter expects positive current to mean charging.  By default AntBmsToCan negates the ANT's current reading, as JuWorkshop's original did.  To check this is right for your BMS, look at **ANT current** on the BMS page **while the battery is charging**.  If it is positive, change *Battery -> Current sign* to `ANT as is`.

A SOFAR ME3000SP's own view can be read with [Sofar2mqtt](https://github.com/cmcgerty/Sofar2mqtt).  Its `battery_power` is a raw unsigned 16 bit number: values below 32768 mean charging and values above mean discharging.


# The Front Panel
A 1.3" SH1106 OLED and a 5-way keypad with SET and RST buttons (the same parts and wiring as AlphaRTU2TCP).  Both are optional; the web panel does everything they do.

<img src="docs/panel/tour.gif" alt="Panel tour" width="430"/>

| Keys | |
|---|---|
| Status pages | LEFT / RIGHT change page; SET or MID opens the menu; RST turns the screen off |
| Menu | UP / DOWN move; SET, MID or RIGHT open; RST or LEFT go back |
| A setting | UP / DOWN scroll its explanation; the value stays on the bottom row; SET changes it |
| Editing | UP / DOWN change (hold to go faster); SET saves; RST cancels |

The first key press only wakes the screen.  It turns off after *Screen off* (2 minutes) without a key press; CAN traffic never keeps it on.

**Status pages**

| | |
|---|---|
| <img src="docs/panel/battery.png" width="300"/> | **Battery**: SOC, volts, amps (positive = charging), what it's doing and at what power, lowest-highest cell, temperature range, MOSFETs. |
| <img src="docs/panel/cells.png" width="300"/> | **Cells**: highest and lowest (with numbers), the difference, balancing, and a bar per cell scaled between lowest and highest, so an out-of-step cell stands out.  The lowest is hollow. |
| <img src="docs/panel/bms.png" width="300"/> | **BMS**: capacity left, the ANT's own current reading (for checking the sign), MOSFET and balancer temperatures, MOSFET states in words. |
| <img src="docs/panel/can.png" width="300"/> | **CAN**: inverter mode and bit rate, frames sent last cycle and when, when the inverter was last heard, the limits being sent, error counters. |

The header shows, on the right: **T** test battery on (or **P** CAN paused, **L** listening only), **B** fresh BMS data, **W** WiFi, a digit for Modbus clients, and **→** / **←**, which flick on for a moment each time CAN frames go out or come in.  Then **Network** and **System** pages (firmware, uptime, restarts, memory, the battery task's longest pass).

**The menu**

| | |
|---|---|
| Inverter | Inverter, Pylon profile, Flags from BMS, Type code, Modules, Announce, Extra frames |
| Battery | Cells, Charge V/cell, Disch V/cell, Charge A, Discharge A, Health, Current sign, Power reading |
| BMS link | Ask the BMS, Ask every, Stale after, Frame gap, Enable pin |
| CAN | Controller (MCP2515 / ESP32 TWAI), Send every, Attempts, One-shot, Health check, Watchdog |
| Debugging | CAN received, CAN sent, Counters, Test battery and its values, Pause CAN, Listen only, SMILE5 experiments, Log level, Reset counters |
| WiFi & name | Status, Name, Network (scan), Password, Connect, Clear |
| Device | Screen off, Modbus writes, Restart |

| | |
|---|---|
| <img src="docs/panel/setting-help.png" width="300"/> | Opening a setting shows what it does - the same words as `include/config.h` - with the value pinned to the bottom row.  [docs/settings.md](docs/settings.md) lists them all. |
| <img src="docs/panel/confirm.png" width="300"/> | Anything that changes what the inverter is told asks first. |
| <img src="docs/panel/can-received.png" width="300"/> | *Debugging -> CAN received*: every ID the inverter sends, how long ago, how many times, and the data. |

Screenshots come from the real panel code, built on a computer: `tools/panel-sim/build.sh`.


# The Web Panel and API
Open `http://AntBmsToCan.local/` (or the IP address shown on the Network page).  Log in as `admin` with the OTA password from `include/secrets.h` (or set `WEB_PASSWORD` there).  You get the live screen with clickable keys (the real menu - your computer's arrow keys work too), a live summary, **every setting with its explanation and a Save button**, WiFi set-up and firmware upload.

The same server has a JSON API (all need the login):

| | |
|---|---|
| `GET /api/status` | firmware, uptime, restarts, WiFi, battery summary, CAN summary, counters |
| `GET /api/bms` | everything in the latest BMS frame, every cell, MOSFET/balancer status in words |
| `GET /api/can` | the frames of the last CAN cycle, and every ID received (count, age, data) |
| `GET /api/settings` | every setting's raw value; `?meta=1` adds labels, explanations, ranges, units |
| `POST /api/settings` | change settings: form fields in raw units, e.g. `cells=22&cclDa=350`; all are checked before any changes.  `reset=<key>` puts one back to its default |
| `POST /api/counters/reset`, `POST /api/restart` | |
| `GET /api/screen`, `POST /api/key?k=up` | the screen buffer, and pressing a key |
| `GET /api/wifi`, `/api/wifi/scan`, `POST /api/wifi/connect`, `/api/wifi/clear` | WiFi |
| `POST /api/update` | firmware upload (multipart field `firmware`) |

```sh
curl -u admin:PASSWORD http://AntBmsToCan.local/api/bms
curl -u admin:PASSWORD -d 'testBattery=1' http://AntBmsToCan.local/api/settings
```
Plain HTTP: fine on a home network, never expose it to the internet.


# Modbus TCP and Home Assistant
Port 502 serves every BMS reading, every cell, what the inverter is told, the CAN and BMS counters, the frames on the bus (input registers, function 04) and every setting (holding registers, functions 03/06/16 - writes can be turned off with *Device -> Modbus writes*).  Answers come from memory, so polling can never hold up the battery side.  Register map: [docs/modbus.md](docs/modbus.md).  A Home Assistant package: [homeassistant/antbmstocan.yaml](homeassistant/antbmstocan.yaml).


# Remote Debugging
- **Network log**: `nc AntBmsToCan.local 23` shows the log history (including start-up) and then live lines.  *Debugging -> Log level*: Errors, Info (one line per CAN cycle), Debug (every BMS frame decoded, every CAN frame sent and received).  The same goes to USB serial at 115200.
  ```
  CAN 6/6 sent | 56.0V -4.3A 99% | cells 2.500-2.573V | 20.0C | BMS age 412ms
  ```
- **Over-the-air updates**: `pio run -e esp32-ota -t upload`, or upload a `firmware.bin` on the web panel.
- **Test battery**: *Debugging -> Test battery* pretends to be an ANT BMS - a complete, valid frame, built from adjustable SOC, current, cell voltage and spread, temperature and MOSFET states, fed through the normal checks.  For bench testing an inverter with no battery.  It is **never remembered**: a restart always turns it off.  So does *Pause CAN*, which stops sending to see how the inverter copes.
- **CAN received / CAN sent / Counters** pages, also on the web (`/api/can`, `/api/status`) and Modbus.
- **Listen only**: receive everything, send nothing - not even acknowledgements - to sit on another system's CAN bus (a real AlphaESS battery, say) and see what it says, without disturbing it.  Never remembered.
- **Restart history**: starts are counted in flash by cause (power loss, brownout, crash), shown on the System page and logged every 15 minutes.
- **Safe mode**: after 3 crashes in a row shortly after starting, it comes up with WiFi and OTA only (no CAN), so a bad build can be replaced without a USB cable.


# How To Build

## Reasons Underpinning Design Choices
### Why not use the internal ESP32 CAN controller?
I know the ESP32 has a CAN controller inbuilt, meaning in theory it is possible to get away with just buying the transceiver.  That said, CAN should run at 5V, and the transceiver only modules mostly run at 3.3V (outside of spec) and are of questionable quality - ala [this garbage SN65HVD230](https://www.ebay.co.uk/itm/266023445479).  Not all transceivers have CAN termination functionality built in (which we need) and further, the libraries out there for CAN using these transceivers (i.e. Sandeep Mistry's) are old and deprecated.  I didn't have success with a multitude of transceivers and libraries.  The 5V MCP2515/TJA1050 CAN module with the MCP_CAN library worked straight away and has been rock solid in performance.  Given the cost was around £5 it really wasn't worth the hassle to get a second rate approach working.


I recognise that the MCP2515 module works at 5V and the ESP32's input pins are only tolerant of 3.3V, as such, we need to protect one output pin from the MCP2515 to the ESP32 - MISO (Master In, Slave Out) by using a bi-directional 3.3V - 5V logic shifter.  MOSI (Master Out, Slave In), CLK and CS are all output pins from the ESP32 and work driven directly at 3.3V, although strictly the MCP2515 wants 3.5V on them at 5V.  INT is not used.

**2026 update:** a sense check of this design against the datasheets, and the better options, are in [docs/can-hardware.md](docs/can-hardware.md).  In short: 3.3V transceivers aren't out of spec (ISO 11898 specifies the bus, not the chip's supply), the TJA1050 is End of Life, and the trouble with the transceivers two years ago was most likely the library (Sandeep Mistry's runs newer ESP32s at half the bit rate asked for) and powering 5 V NXP chips from 3.3 V.  **v3 is built with an SN65HVD230 board** on the ESP32's own CAN controller, using Espressif's own driver - its 120 ohm terminator is soldered on.  The MCP2515 build below still works, unchanged (the firmware finds it), and is what the live ME3000SP box runs.


## Parts List
1. An ESP32 microcontroller

2. A CAN transceiver: **v3** an SN65HVD230 board (3.3V, 120 ohm fitted) plus a 10k resistor (CTX to 3V3) - see [docs/hardware.md](docs/hardware.md).  **Or, the original build:** an MCP2515/TJA1050 CAN module

3. **MCP2515 build only:** a bi-directional (at least single channel) 3.3V - 5V logic shifter

4. **If using a prototyping board** A prototyping board - 120mm x 80mm OR

5. **If using a breadboard** A smallish breadboard

6. **If needed** Miscellaneous 2.54mm pitch male and female headers, and mix of varying length jumper wires

7. Some 2 Core or 3 Core 30 AWG Cable***

8. 2 * 3.5k resistors (1 if you use a display)

9. **Optional** A 1.3" SH1106 128x64 I2C OLED (4 pin) and a 5-way navigation keypad with SET and RST buttons (one with no VCC pin and no resistors) - see [docs/hardware.md](docs/hardware.md)


*** You will need enough 2 or 3 core cable to reach from your AntBMS to the AntBmsToCan device.  Black is likely to be a better colour for the project.  You need 2 core cable if you use a display.  If you don't use a display you need 3 core cable.


### ESP32 + optional case : ESP32-WROOM-32E : Development Board Dual Core : LATEST!
<img src="Pics/ESP32.png" alt="ESP32-WROOM-32E" width="500"/>

Forgoe the box.  I guess any ESP32 variant will do, but I use the 38 pin version with 3V3 and GND at the top left and right respectively.  I bought [for £6.95 including P&P](https://www.ebay.co.uk/itm/195866751998)



### Mcp2515 CAN Bus Module TJA1050 Receiver SPI Module Arduino _UK Fast
<img src="Pics/MCP2515.PNG" alt="MCP2515" width="500"/>

I bought [for £4.90 including P&P](https://www.ebay.co.uk/itm/154316486567)



### 4 x 4-channel Bi-Directional Logic Level Shifter Converter 3.3V 5V, arduino etc
<img src="Pics/logicshifter.png" alt="Logic Shifter" width="500"/>

I bought four of these [for £4.00 including P&P](https://www.ebay.co.uk/itm/192935589714)



### Prototype Board - Double Sided - 80x120mm - 8x12cm Green / Silver - UK Free P&P
<img src="Pics/PrototypingBoard.PNG" alt="Prototyping Board" width="500"/>

I bought [this for £2.99 including P&P](https://www.ebay.co.uk/itm/266162433248)



### 830 Point Prototype PCB Breadboard MB102 + 65pcs Jump Cable Wires + Power Module
<img src="Pics/breadboard.jpg" alt="Breadboard" width="500"/>

I bought [this for £5.95 including P&P](https://www.ebay.co.uk/itm/262622284308) which included a power module (not really needed) and jumper wires



### 40pin 2.54mm Single Row Male Pin Header for Arduino uno MINI R3 ETC snap to size
<img src="Pics/MaleHeader.jpg" alt="Male Headers" width="500"/>

You can buy male headers [here](https://www.ebay.co.uk/itm/123991187180)



### Single Row Round Hole Female Header Pin Header 2.54MM 1*4/40P 2*40 Gold Plated
<img src="Pics/FemaleHeader.jpg" alt="Female Headers" width="500"/>

You can buy female headers [here](https://www.ebay.co.uk/itm/354733633355)



### 40 PIN DUPONT WIRE BREADBOARD JUMPER WIRES RIBBON CABLES M-F/M-M/F-F 10/20/30CM
<img src="Pics/JumperWires.jpg" alt="Jumper Wires" width="500"/>

You can buy a selection of jumper wires [here](https://www.ebay.co.uk/itm/223760125560)





My breadboard implementation below uses:
- 6 * 10cm Male to Female Jumper Wire
- 7 * 10cm Male to Male Jumper Wire
- 1 * 10cm Female to Female Jumper Wire (CAN termination)
- No female headers
- Breadboard
- 2 * 6 pin male headers for the logic shifter
- Up to 3 * 10cm Male to Male Jumper Wire (one end cut off and twisted to three core or two core cable, depending on need)

But ultimately, your build is unique to you, so only buy what you need!


## Schematic and ESP32 Pinout
### The v3 build (SN65HVD230)
Either ESP32 board works - the 30-pin DevKit V1 (USB-C or micro-USB) or a 38-pin DevKitC-style board - with the same firmware and the same GPIOs; only where the pins sit differs.  Wiring tables for each, pin by pin, are in [docs/hardware.md](docs/hardware.md#which-esp32-board-30-pin-or-38-pin).

**30-pin ESP32 DevKit V1**

![Complete wiring, 30-pin DevKit V1](docs/wiring-30pin.svg)

**38-pin DevKitC-style board**

![Complete wiring, 38-pin DevKitC-style board](docs/wiring-38pin.svg)

**The CAN connection in detail**: the SN65HVD230 board and its 10k pull-up, and the bus to the inverter with the plug's pin numbers and the meter checks.

![SN65HVD230 board to the ESP32 and the inverter](docs/can-sn65hvd230.svg)

![The CAN bus, termination and the RJ45 pins](docs/can-bus.svg)

**Pin-by-pin references:** [30-pin pinout](docs/pinout-30pin.svg) · [38-pin pinout](docs/pinout-38pin.svg) · [MCP2515 build](docs/can-mcp2515.svg).  The drawings are generated by `docs/make_pinouts.py` and `docs/make_can_diagrams.py` - change their pin lists and run them again if `include/pins.h` changes.

### The original build (MCP2515)
Still supported: the firmware finds an MCP2515 if one is fitted.  Its CAN wiring on its own:

![MCP2515 module and level shifter](docs/can-mcp2515.svg)

The original full schematic is below and you can click on it to open a larger copy.  The construction steps after it are for this build.

<a href="Pics/Schematic.PNG" target="_new"><img src="Pics/Schematic.PNG" alt="Schematic" width="1000"/></a>

You can download a PDF of the schematic [here](Pics/Schematic.PDF).

**Note:** the schematic shows the BMS connected to ESP32 pins 1 (TX) and 3 (RX).  Those pins are UART0, which is the USB serial port used for debugging.  The code (and the working build) uses UART2: **GPIO16 (RX2) receives from the BMS TX and GPIO17 (TX2) sends to the BMS RX**.  Follow the construction steps below rather than the schematic for these two wires.


The ESP32 pinout is here for your reference and you can click on it to open a larger copy.  Credit to [uPesy](https://www.upesy.com/blogs/tutorials/esp32-pinout-reference-gpio-pins-ultimate-guide) for creating this image as part of their awesome guide.

<a href="Pics/doc-esp32-pinout-reference-wroom-devkit.webp" target="_new"><img src="Pics/doc-esp32-pinout-reference-wroom-devkit.webp" alt="ESP32" width="1000"/></a>




## Construction
The breadboard build of the core parts.  For the OLED (GPIO21 SDA, GPIO22 SCL) and the keypad (GPIO32, 25, 26, 27, 14, 12, 15 and COM to GND), see [docs/hardware.md](docs/hardware.md).
1. Push the ESP32 in at the bottom of the breadboard in the middle
2. Push the logic shifter in just above
3. Rest the MCP2515 nearby, perhaps some double sided tape to the top of the breadboard
4. Use a M-M jumper wire to connect 5V to the left rail for 5V
5. Use a M-M jumper wire to connect GND to the right rail for GND
6. Use a M-M jumper wire to connect 3V3 to LV on the logic converter
7. Use a M-M jumper wire to connect GPIO19 (VSPI_MISO) to LV1 on the logic converter
8. Use a M-F jumper wire to connect HV1 on the logic converter to (MI)SO on MCP2515
9. Use a M-M jumper wire to connect the GND rail to GND on the LV side of the logic converter
10. Use a M-M jumper wire to connect the GND rail to GND on the HV side of the logic converter
11. Use a M-M jumper wire to connect the 5V rail to HV on the logic converter
12. Use a M-F jumper wire to connect GPIO23 (VSPI_MOSI) to (MO)SI on the MCP2515
13. Use a M-F jumper wire to connect GPIO18 (VSPI_CLK) to SCK on the MCP2515
14. Use a M-F jumper wire to connect GPIO5 (VSPI_CS) to CS on the MCP2515
15. Use a M-F jumper wire to connect the 5V rail to VCC on the MCP2515
16. Use a M-F jumper wire to connect the GND rail to GND on the MCP2515
17. Use a M-M (one end cut off) jumper wire to connect the GND rail to one of the cores of the 3 (or 2) core cable
18. Use a M-M (one end cut off) jumper wire to connect GPIO17 (TX2) to one of the cores of the 3 core cable (if not using a display)
19. Use a M-M (one end cut off) jumper wire to connect GPIO16 (RX2) to one of the cores of the 3 (or 2) core cable
20. Use a F-F jumper wire to bridge the terminating resistor port on the MCP2515

And here is the finished design on a breadboard ready for the GND/TX/RX comm wires to the BMS and CAN H and CAN L to the inverter:


<a href="Pics\IMG_1452.JPG" target="_new"><img src="Pics\IMG_1452.JPG" alt="Assembled" width="500"/></a>


<a href="Pics\IMG_1454.JPG" target="_new"><img src="Pics\IMG_1454.JPG" alt="Assembled 2" width="500"/></a>


<a href="Pics\IMG_1456.JPG" target="_new"><img src="Pics\IMG_1456.JPG" alt="Assembled 3" width="500"/></a>


# Programming
## Configuration
1. Copy `include/secrets.h.example` to `include/secrets.h` and fill in your WiFi network (the *built-in* network: always kept as a fallback) and an OTA password (also the web panel's password).  It is git-ignored.
2. Optionally, change the defaults in [include/config.h](include/config.h): cell count, voltage and current limits, inverter, and so on, each with its explanation.  You don't have to: **every setting can be changed afterwards** on the panel, the web panel, the web API or Modbus, and is kept in flash across restarts and updates.  [docs/settings.md](docs/settings.md) lists them all.
3. Everything else (pins, ports) is in `include/pins.h` and `include/config.h`.

**Check before connecting to a real inverter:** Cells, Charge V/cell, Disch V/cell, Charge A, Discharge A, Current sign and Inverter.  The defaults are the original 22S LTO set-up (2.618 V / 1.950 V per cell, 40 A each way, ME3000 Pylon, LEGACY).

## Software
The project is built with [PlatformIO](https://platformio.org/).  The platform and library versions are pinned in [platformio.ini](platformio.ini) (the same Arduino core 3.3 platform as AlphaRTU2TCP), so PlatformIO downloads everything it needs on the first build.

1. Install [VS Code](https://code.visualstudio.com/) and the PlatformIO IDE extension (or the [PlatformIO Core CLI](https://docs.platformio.org/en/latest/core/installation/index.html)).
2. If your ESP32 board uses a CH340 USB chip, install the [Wemos CH340 Driver](https://www.wemos.cc/en/latest/ch340_driver.html).
3. Open the project folder, then Build and Upload from the PlatformIO toolbar.  From a terminal, use:
```
pio run -e esp32                     # build
pio run -e esp32 -t upload           # build and flash over USB (the first time, and to recover)
pio run -e esp32-ota -t upload       # build and flash over WiFi to AntBmsToCan.local
pio device monitor                   # serial output at 115200
pio test -e native                   # unit tests of the BMS decoder and CAN encoders, on this computer
```
The first flash after upgrading from v2 must be over USB (the flash layout changed, for OTA).  Settings start from `include/config.h`.

Libraries used (installed automatically):
1. mcp_can by coryjfowler (1.5.1)
2. Adafruit SH110X (2.1.15)

After uploading, the serial monitor should show `Battery task started` and `MCP2515: initialised for ME3000SP Pylon, 500 kbit/s, 11-bit IDs`.  Without a BMS connected you'll see `waiting for the first valid BMS frame`.  To check everything without a battery, switch on *Debugging -> Test battery*: you'll see a `CAN ... sent` line each second.  (It's off again after any restart, so it can't be left on by accident.)  Congratulations.  You are ready to take out to the battery for final setup.


# Final Setup
OK so, as alluded to already...  You may use a display or you may not.  Follow the appropriate steps:

## Using A Display
Cool, just like me.  You just need two core wire to hook up to the BMS and a single 3.5k resistor.

- Cut back the sheath of GND from the AntBMS comms wire to the display and connect one of the cores to it
- Cut back the sheath of TX out on the AntBMS comms wire to the display and connect the other core to it
- Connect the 3.5k resistor to the other end of your TX core
- Connect the other end of the 3.5k resistor to the M-M you butchered and plugged into GPIO16 (RX2) of the ESP32
- Connect the GND from the AntBMS comms wire to the GND rail on your AntBmsToCan
- Connect CAN H to CAN H of your inverter (You may need to fashion up or otherwise obtain a crimped cable to plug in to the socket)
- Connect CAN L to CAN L of your inverter (You may need to fashion up or otherwise obtain a crimped cable to plug in to the socket)


The moment you connect up the CAN H and CAN L and power on the device, your inverter will likely automatically flick into automatic CAN mode as per my SOFAR.

## Without A Display
A little bit more work as we need to pretend to be the display.  You need three core wire to hook up to the BMS and two 3.5k resistors.  You may need to fashion up a comms cable to fit the port.

- Cut back the sheath of GND from the AntBMS comms port and connect one of the cores to it
- Cut back the sheath of TX out on the AntBMS comms wire and connect a core to it
- Cut back the sheath of RX out on the AntBMS comms wire and connect the final core to it
- Connect the 3.5k resistor to the other end of your TX core
- Connect the 3.5k resistor to the other end of your RX core
- Connect the other end of the TX core 3.5k resistor to the M-M you butchered and plugged into GPIO16 (RX2) of the ESP32
- Connect the other end of the RX core 3.5k resistor to the M-M you butchered and plugged into GPIO17 (TX2) of the ESP32
- Connect the GND from the AntBMS comms wire to the GND rail on your AntBmsToCan
- Connect CAN H to CAN H of your inverter (You may need to fashion up or otherwise obtain a crimped cable to plug in to the socket)
- Connect CAN L to CAN L of your inverter (You may need to fashion up or otherwise obtain a crimped cable to plug in to the socket)

The moment you connect up the CAN H and CAN L and power on the device, your inverter will likely automatically flick into automatic CAN mode as per my SOFAR.


## My Setup
My implementation, together with a Sofar2MQTT on a prototyping board all in a project box looks like so:


<a href="Pics\project.jpeg" target="_new"><img src="Pics\project.jpeg" alt="Project" width="500"/></a>


Best of luck!



# Documentation
| | |
|---|---|
| [docs/hardware.md](docs/hardware.md) | Parts and every connection of the v3 board (SN65HVD230, or the MCP2515 module) |
| [docs/can-hardware.md](docs/can-hardware.md) | The MCP2515/TJA1050 design checked against the datasheets; using the ESP32's own CAN controller with a TJA1051 / TJA1057 / SN65HVD230 board instead, and which need 5 V |
| [docs/battery-limits.md](docs/battery-limits.md) | **Start here if you look after the battery:** who stops charging and discharging, and when - every limit on one ladder, in plain English |
| [docs/inverter-modes.md](docs/inverter-modes.md) | The three inverter modes, every frame byte by byte, wiring to the SMILE5 (finding the CAN pair with a meter), and the SMILE5 bench test plan |
| [docs/settings.md](docs/settings.md) | Every setting (generated from the firmware) |
| [docs/modbus.md](docs/modbus.md) | Modbus TCP register map |
| [docs/README.md](docs/README.md) | The SOFAR ME3000SP and AlphaESS SMILE5 battery CAN protocols, from their firmware |
| [CLAUDE.md](CLAUDE.md) | Notes for development: design decisions, testing, gotchas |

# Future Development
For reference, the Pylontech CAN protocol specification document is [here](Pics/pylon-bms-protocol-can-can-20161103.pdf).

- Bench test against the AlphaESS SMILE5 ([plan](docs/inverter-modes.md#smile5-bench-test-plan)) and try General Lithium mode on an ME3000SP
- Only if the SMILE5 insists on more than we send: listen to a real AlphaESS battery (the SMILE-B3) to learn what it sends ([plan](docs/inverter-modes.md#listening-to-a-real-one-the-smile-b3))
- Charge/discharge current limits that reduce as cells approach their limits or when the BMS opens a MOSFET
- Send alarms and warnings to CAN message 0x359, derived from the BMS MOSFET status
- Send force charge request to CAN message 0x35C when a discharge tolerance has been reached

# AntBmsToCan Around The World
If you build your own AntBmsToCan, be sure to send me pictures of it in action so I can add it to this page!  I'd love to hear from you.