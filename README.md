# AntBmsToCan
## An ESP32 and MCP2515/TJA1050 CAN module based DIY project to enable CAN-bus comms between inverters and DIY solar batteries which use AntBMS.

The project needs very little soldering, making use of off-the-shelf components and jumper wires to do most of the heavy lifting.  That said, if you are making your own solar battery the chances are you are not adverse to soldering anyway.  The project makes use of robust and reliable components in order to ensure solid communication between the BMS and the inverter.  It has been running continually on a SOFAR ME3000SP since late 2023 without a hiccup.  It optionally supports WiFi and MQTT so that values, errors and other output can be easily consumed to help debugging - ideal when you don't have the means to run a laptop or desktop over to where your battery lives.


It's designed to run on an ESP32 microcontroller with a small amount of supporting components.  Estimated cost to build is around £15.


The project was born out of the fact that trying to get a DIY battery to work smartly with an inverter is essentially impossible.  The bulk have no choice but to rely on Lead Acid settings with voltages, currents and what not set with tolerances to best guess when full and empty.  The project works by hooking into the data which is sent between the AntBMS and its optional display.  It packages up the data in a format suitable for CAN communications and fires it along the CAN line to the inverter.  It is a relatively simple (in the grand scheme of things) premise but works to good effect.  You don't need the optional AntBMS display for this to work.


This project extends a heavy thanks to the work done by the following talented individuals:
- [JuWorkshop - AntBms-to-Ve.Can-Victron-Venus](https://github.com/JuWorkshop/AntBms-to-Ve.Can-Victron-Venus)
- [Sebastian Muszynski - ESPhome Ant BMS](https://github.com/syssi/esphome-ant-bms)
- [SetFireLabs - Pylontech CAN Reading & CAN Replication](https://www.setfirelabs.com/green-energy/pylontech-can-reading-can-replication)


### Inverters Confirmed Working:
```
Any SOFAR inverters - using Pylontech
*Other makes and models will likely work too as BMS CAN-bus is largely an adopted standard specification originally devised by Pylontech.  Be sure to let me know if yours needs adding!
```

<a href="Pics\IMG_1452.JPG" target="_new"><img src="Pics\IMG_1452.JPG" alt="Assembled" width="500"/></a>


We will run through how it works and the optional MQTT communications first, then look at building and implementation.  I will endeavour to help if you get stuck.  Try email or [Facebook](https://www.facebook.com/mydan100/).


Enjoy.


Daniel Young 2023/24 [daniel@mydan.com](daniel@mydan.com)


# How It Works

## Listening to the BMS
The ANT BMS sends a 140 byte status frame whenever it is asked for one, normally by its display.  AntBmsToCan feeds every byte it hears into a parser which never waits for data: it looks for the frame header (`AA 55 AA FF`), collects the rest of the frame, and then validates it:

- the checksum must be correct, and
- the number of cells reported must match `CELL_COUNT`. This stops a corrupt frame from changing the charge/discharge voltages sent to the inverter, because those voltages scale with the cell count.

A frame that passes both checks becomes the "latest status".  It doesn't matter who asked for the frame (the display, or AntBmsToCan when there is no display), so it works the same either way.

## Talking to the inverter
Separately, once a second (the interval the Pylontech protocol specifies), the latest status is turned into a set of CAN messages and sent to the inverter.

- **If no valid frame has been received for 10 seconds** (`BMS_STALE_TIMEOUT`), AntBmsToCan **stops sending**.  The inverter then falls back to its own "lost the BMS" handling rather than charging or discharging on stale numbers.
- Each CAN message is checked after sending (did it actually get onto the bus and acknowledged?) and retried up to 3 times.  A failed message doesn't stop the others from being sent.
- Every 5 seconds the MCP2515 is checked to make sure it is still configured correctly (e.g. after a power glitch) and is re-initialised if not.
- A watchdog restarts the ESP32 if the program ever stalls for 8 seconds.

The inverter sends its own message (`0x305`) once a second.  AntBmsToCan doesn't need it, but it counts it as a sign the inverter is alive.

## CAN Messages
All messages are standard (11 bit) IDs at 500 kbps.  Multi-byte values are little endian (low byte first).  The Pylontech specification is [here](Pics/pylon-bms-protocol-can-can-20161103.pdf).

There are two profiles, chosen with `CAN_PROFILE`:
- `CAN_PROFILE_LEGACY` (default): byte for byte what AntBmsToCan has sent since 2023, quirks and all.  Proven on a SOFAR ME3000SP.
- `CAN_PROFILE_PYLON_SPEC`: follows the Pylontech document.

Example values are from a real 22S LTO frame: 56.0 V, 99% SOC, ANT current +4.3 A, both MOSFETs on.  The temperatures are MOSFET 20 °C and cell sensors 17/17/18/18 °C.

| ID | Contents | LEGACY | PYLON_SPEC |
|---|---|---|---|
| 0x351 | Charge voltage limit (0.1 V), charge current limit (0.1 A), discharge current limit (0.1 A), discharge voltage limit (0.1 V) | `3F 02 90 01 90 01 AD 01`<br>57.5 V, 40 A, 40 A, 42.9 V | Same |
| 0x355 | SOC (%), SOH (%), SOC × 10 | `63 00 64 00 DE 03 00 00` | Same |
| 0x356 | Voltage (0.01 V), current (0.1 A, positive = charging), temperature (0.1 °C) | `E0 15 D5 FF C8 00 00 00`<br>Temperature is the BMS **MOSFET** | `E0 15 D5 FF B4 00`<br>Temperature is the **hottest connected cell sensor** (falls back to the MOSFET) |
| 0x359 | Protection flags, alarm flags, pack count, `'P'`, `'N'` | `00 00 00 00 00 00 00 00` | `00 00 00 00 01 50 4E` |
| 0x35C | Bit 7 charge enable, bit 6 discharge enable | `00 00 00 00 00 00 00 00`<br>(read literally: both disabled, which the SOFAR ignores) | `C0 00` both enabled.  With `CAN_SPEC_ENABLE_FLAGS_FROM_BMS`, each bit follows its BMS MOSFET |
| 0x35E | Manufacturer name | `PYLOYLON` (a long standing quirk) | `PYLON   ` |

If you try `CAN_PROFILE_PYLON_SPEC`, do it while you can watch the inverter.  If it misbehaves, go back to `CAN_PROFILE_LEGACY`.

### Current sign
The inverter expects positive current to mean charging.  By default AntBmsToCan negates the ANT's current reading, as JuWorkshop's original did.  To check this is right for your BMS, watch `current` (as reported by the ANT) in the serial output (`LOG_LEVEL_DEBUG`) or MQTT **while the battery is charging**.  If it is positive, set `ANT_CURRENT_POSITIVE_IS_CHARGE` to `true`.

A SOFAR ME3000SP's own view can be read with [Sofar2mqtt](https://github.com/cmcgerty/Sofar2mqtt).  Its `battery_power` is a raw unsigned 16 bit number: values below 32768 mean charging and values above mean discharging.


# Serial Output
Connect the USB port and open a serial monitor at 115200 baud (`pio device monitor`).  The amount of output is set by `LOG_LEVEL`:

- `LOG_LEVEL_ERROR`: problems only.
- `LOG_LEVEL_INFO` (default): problems, plus a single line per CAN cycle:
  ```
  CAN 6/6 sent | 56.0V -4.3A 99% | cells 2.500-2.573V | 20.0C | BMS age 412ms
  ```
  The current and temperature are the values sent to the inverter.  "BMS age" is how old the BMS data was when sent.
- `LOG_LEVEL_DEBUG`: everything.  This includes every raw BMS frame, every decoded value with the MOSFET/balancer status explained, and every CAN message sent and received.  It's useful for setting up, and too chatty to leave on.


# MQTT Communication
WiFi and MQTT are optional and off by default (`USE_WIFI_AND_MQTT`).  The program no longer waits for WiFi or MQTT.  It connects in the background and retries now and again.  The CAN messages carry on if WiFi or the broker is unavailable.  However, an attempt to reach an unavailable broker can still hold up the program for a couple of seconds, so for now **WiFi and MQTT are still recommended for testing only**.  Moving them onto their own task, so they can never delay the CAN messages, is planned.

## bms/details
The MQTT topic to subscribe to is:
```
AntBmsToCan/bms/details
```
Every 10 seconds a message is sent on this topic.  The payload is a JSON object of every reading from the BMS, plus AntBmsToCan's own counters, for example:

```
{
    "rawTotalVoltage": 560,              (0.1 V)
    "rawCurrent": 43,                    (0.1 A, signed, as reported by the ANT)
    "rawSoc": 99,
    "rawTemperatureMosfet": 20,
    "rawMaxCellVoltage": 2573,           (mV)
    "rawMinCellVoltage": 2500,           (mV)
    "totalVoltage": 56.0,
    "cells": 22,
    "cellVoltage1": 2.532,               (one per cell, up to "cells")
    ...
    "current": 4.3,                      (A, as reported by the ANT)
    "soc": 99,
    "totalBatteryCapacitySetting": 120.000,
    "capacityRemaining": 116.718,
    "batteryCycleCapacity": 15249.378,
    "totalRuntime": 33540491,            (s, the BMS's own uptime)
    "temperatures1Mosfet": 20,
    "temperatures2Balancer": 19,
    "temperatures3Sensor1": 17,
    "temperatures4Sensor2": 17,
    "temperatures5Sensor3": 18,
    "temperatures6Sensor4": 18,
    "chargeMosfetStatus": 1,
    "chargeMosfetStatusText": "On",
    "chargingSwitch": 1,
    "dischargeMosfetStatus": 1,
    "dischargeMosfetStatusText": "On",
    "dischargingSwitch": 1,
    "balancerStatus": 0,
    "balancerStatusText": "Off",
    "balancerSwitch": 0,
    "power": 240,                        (W)
    "cellWithHighestVoltage": 18,
    "maxCellVoltage": 2.573,
    "cellWithLowestVoltage": 7,
    "minCellVoltage": 2.500,
    "deltaCellVoltage": 0.073,
    "averageCellVoltage": 2.545,
    "batteryStrings": 22,
    "canCurrent": -4.3,                  (A, as sent to the inverter)
    "canTemperature": 20.0,              (C, as sent to the inverter)
    "canProfile": "LEGACY",
    "bmsDataAgeMs": 412,
    "_bmsValidResponseCounter": 1234,
    "_bmsInvalidResponseCounter": 0,     (sum of the three below)
    "_bmsBadChecksumCounter": 0,
    "_bmsBadCellCountCounter": 0,
    "_bmsPartialFrameCounter": 0,
    "_bmsDiscardedBytes": 0,
    "_canSuccessCounter": 1230,          (cycles where every message was sent)
    "_canFailureCounter": 0,             (cycles where at least one message failed)
    "_canFramesFailedCounter": 0,
    "_canSkippedStaleCounter": 0,
    "_canReinitialisations": 0,
    "_inverterHeartbeats": 1229,
    "_uptimeSeconds": 1240
}
```
The payload is sent as compact JSON on a single line.  The units in brackets above are for explanation only.

## Errors
In addition, the following topics are published when something goes wrong.  Only the most recent event of each kind is held, and they are sent in between the CAN work.
```
AntBmsToCan/bms/notenoughdata
AntBmsToCan/bms/failedchecksum
AntBmsToCan/bms/badcellcount
AntBmsToCan/can/failsend
AntBmsToCan/can/txerrorcount
```
### bms/notenoughdata
The BMS line went quiet part way through a frame.
```
{"bytesReceived": 70}
```
We expect 140.

### bms/failedchecksum
A whole frame arrived but its checksum was wrong, akin to data being corrupted by noise on the line.
```
{"frameChecksum": 7565, "calculatedChecksum": 7564}
```

### bms/badcellcount
A frame with a correct checksum reported a different number of cells to `CELL_COUNT`.  Check `CELL_COUNT` matches your battery.
```
{"cellsReported": 8, "cellsExpected": 22}
```

### can/failsend
A CAN message could not be sent after 3 attempts.  This usually means the inverter is off or the CAN H/L wiring is wrong.
```
{"id": "0x351", "canResult": 2}
```
Where canResult is the error code from the MCP_CAN library and can be one of:
```
#define CAN_OK             (0)
#define CAN_FAILINIT       (1)
#define CAN_FAILTX         (2)
#define CAN_MSGAVAIL       (3)
#define CAN_NOMSG          (4)
#define CAN_CTRLERROR      (5)
#define CAN_GETTXBFTIMEOUT (6)
#define CAN_SENDMSGTIMEOUT (7)
#define CAN_FAIL           (0xff)
```

### can/txerrorcount
This is the MCP2515's current transmit error counter, checked every 5 seconds and published when it's above zero.  It rises with bus errors and falls again with successful transmissions.
```
{"txErrorCount": 8}
```


# How To Build

## Reasons Underpinning Design Choices
### Why not use the internal ESP32 CAN controller?
I know the ESP32 has a CAN controller inbuilt, meaning in theory it is possible to get away with just buying the transceiver.  That said, CAN should run at 5V, and the transceiver only modules mostly run at 3.3V (outside of spec) and are of questionable quality - ala [this garbage SN65HVD230](https://www.ebay.co.uk/itm/266023445479).  Not all transceivers have CAN termination functionality built in (which we need) and further, the libraries out there for CAN using these transceivers (i.e. Sandeep Mistry's) are old and deprecated.  I didn't have success with a multitude of transceivers and libraries.  The 5V MCP2515/TJA1050 CAN module with the MCP_CAN library worked straight away and has been rock solid in performance.  Given the cost was around £5 it really wasn't worth the hassle to get a second rate approach working.


I recognise that the MCP2515 module works at 5V and the ESP32's input pins are only tolerant of 3.3V, as such, we need to protect one output pin from the MCP2515 to the ESP32 - MISO (Master In, Slave Out) by using a bi-directional 3.3V - 5V logic shifter.  MOSI (Master Out, Slave In), CLK and CS are all output pins and so we don't need to protect those.  INT is not used.


## Parts List
1. An ESP32 microcontroller

2. An MCP2515/TJA1050 CAN module

3. A bi-directional (at least single channel) 3.3V - 5V logic shifter

4. **If using a prototyping board** A prototyping board - 120mm x 80mm OR

5. **If using a breadboard** A smallish breadboard

6. **If needed** Miscellaneous 2.54mm pitch male and female headers, and mix of varying length jumper wires

7. Some 2 Core or 3 Core 30 AWG Cable***

8. 2 * 3.5k resistors (1 if you use a display)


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
The full schematic is below and you can click on it to open a larger copy.  This is what we will be building today.

<a href="Pics/Schematic.PNG" target="_new"><img src="Pics/Schematic.PNG" alt="Schematic" width="1000"/></a>

You can download a PDF of the schematic [here](Pics/Schematic.PDF).

**Note:** the schematic shows the BMS connected to ESP32 pins 1 (TX) and 3 (RX).  Those pins are UART0, which is the USB serial port used for debugging.  The code (and the working build) uses UART2: **GPIO16 (RX2) receives from the BMS TX and GPIO17 (TX2) sends to the BMS RX**.  Follow the construction steps below rather than the schematic for these two wires.


The ESP32 pinout is here for your reference and you can click on it to open a larger copy.  Credit to [uPesy](https://www.upesy.com/blogs/tutorials/esp32-pinout-reference-gpio-pins-ultimate-guide) for creating this image as part of their awesome guide.

<a href="Pics/doc-esp32-pinout-reference-wroom-devkit.webp" target="_new"><img src="Pics/doc-esp32-pinout-reference-wroom-devkit.webp" alt="ESP32" width="1000"/></a>




## Construction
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
All settings are at the top of [src/main.cpp](src/main.cpp), down to `END OF BASIC SETTINGS`.  Verify/customise the following for your needs:
```
- CELL_COUNT to the number of cells in series in your battery (frames from the BMS reporting a different number are rejected)
- CHARGE_VOLTAGE_LIMIT_CVL_IN_MILLIVOLTS to the millivolts max charge per cell (See comments about how this works in the file)
- CHARGE_CURRENT_LIMIT_IN_TENTHS_OF_AN_AMP to the tenths of an amp max charge current
- DISCHARGE_CURRENT_LIMIT_IN_TENTHS_OF_AN_AMP to the tenths of an amp max discharge current
- DISCHARGE_VOLTAGE_LIMIT_DVL_IN_MILLIVOLTS to the millivolts min discharge per cell
- CAN_PROFILE, leave as CAN_PROFILE_LEGACY unless you want to try the spec-correct messages (see CAN Messages above)
- ANT_CURRENT_POSITIVE_IS_CHARGE (see Current sign above)
- If you want to use WiFi and MQTT, ensure '#define USE_WIFI_AND_MQTT' is NOT commented out with //, then:
-   Set WIFI_SSID to your WiFi Access Point name
-   Set WIFI_PASSWORD to your WiFi password
-   Set MQTT_SERVER to your MQTT broker IP
-   Set MQTT_PORT to your MQTT broker port (Default is 1883)
-   Set MQTT_USERNAME to a username configured in your MQTT broker (empty string for none)
-   Set MQTT_PASSWORD to a password configured in your MQTT broker
-   Set DEVICE_NAME to a different name if you wish.  NB: The device name is used as the MQTT base topic and presence on the network.  This is useful if you have more than one AntBmsToCan
```

The advanced settings below that include `LOG_LEVEL` (how chatty the serial output is), the timings described in How It Works, and `USE_SHORTING_PIN`.  With `USE_SHORTING_PIN`, AntBmsToCan only talks to the BMS and inverter while GPIO13 is held at 3.3V; it is pulled down internally, so disconnected means off.

## Software
The project is built with [PlatformIO](https://platformio.org/).  The platform and library versions are pinned in [platformio.ini](platformio.ini), so PlatformIO downloads everything it needs on the first build.

1. Install [VS Code](https://code.visualstudio.com/) and the PlatformIO IDE extension (or the [PlatformIO Core CLI](https://docs.platformio.org/en/latest/core/installation/index.html)).
2. If your ESP32 board uses a CH340 USB chip, install the [Wemos CH340 Driver](https://www.wemos.cc/en/latest/ch340_driver.html).
3. Open the project folder, then Build and Upload from the PlatformIO toolbar.  From a terminal, use:
```
pio run                     # build
pio run -t upload           # build and flash
pio device monitor          # serial output at 115200
```

Libraries used (installed automatically):
1. mcp_can by coryjfowler (1.5.1)
2. PubSubClient by Nick O'Leary (2.8)
3. Adafruit SH110X (2.1.15), for display support planned in a future version

After uploading, the serial monitor should show `MCP2515: initialised`.  With the 22S test frame enabled (`USE_FIXED_MESSAGE_FOR_DEBUGGING true`) you'll see a `CAN ... sent` line each second; without a BMS connected you'll see `waiting for the first valid BMS frame`.  If you have enabled WiFi and MQTT, it should connect to WiFi and MQTT (confirming those details are right) and you may see some messages on your MQTT broker.  I suggest using [MQTT Explorer](https://mqtt-explorer.com/).  Congratulations.  You are ready to take out to the battery for final setup.

Remember to set `USE_FIXED_MESSAGE_FOR_DEBUGGING` back to `false` before installing it for real!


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



# Future Development
For reference, the Pylontech CAN protocol specification document is [here](Pics/pylon-bms-protocol-can-can-20161103.pdf).

- Move WiFi/MQTT onto its own FreeRTOS task, so it can never delay the CAN messages.  WiFi and MQTT can then be left on permanently
- Settings secrets (WiFi/MQTT credentials) moved into a `secrets.h` kept out of source control
- Automated tests of the BMS parsing and CAN encoding, run on a PC (`pio test`)
- OTA (over the air) firmware updates
- SH1106 128x64 I2C OLED display showing battery, cell and link status, woken by a button
- Charge/discharge current limits that reduce as cells approach their limits or when the BMS opens a MOSFET
- Send alarms and warnings to CAN message 0x359, derived from the BMS MOSFET status
- Send force charge request to CAN message 0x35C when a discharge tolerance has been reached

# AntBmsToCan Around The World
If you build your own AntBmsToCan, be sure to send me pictures of it in action so I can add it to this page!  I'd love to hear from you.