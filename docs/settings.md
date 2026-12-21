# Settings reference

Generated from the settings table in `src/Settings.cpp` by `tools/panel-sim/build.sh` - don't edit by hand.

Every setting can be changed on the front panel (Menu -> *group*), on the web panel (Settings), with the web API (`POST /api/settings` with `key=raw value`) or over Modbus TCP (holding register = Reg).  **Raw** values are whole numbers in the unit shown with the decimal point removed: Charge A 40.0 A is raw `400`.  Defaults come from `include/config.h`.  Settings are kept in flash, except **Debugging**, which is back to its default at every start.

Flags: **confirm** = the panel asks before changing it (it changes what the inverter is told); **restart** = takes effect after a restart; **not kept** = never saved.


## Inverter

| Reg | Key | Panel label | Range | Default | Flags |
|---|---|---|---|---|---|
| 0 | `inverter` | Inverter | 0 = ME3000 Pylon, 1 = ME3000 GenLi, 2 = SMILE5 | ME3000 Pylon (raw 0) | confirm  |
| 1 | `canProfile` | Pylon profile | 0 = LEGACY, 1 = PYLON_SPEC | LEGACY (raw 0) | confirm  |
| 2 | `flagsFromBms` | Flags from BMS | 0 = Off, 1 = On | Off (raw 0) | confirm  |
| 3 | `typeCode` | Type code | 0 to 255 (raw 0 to 255) | 24 (raw 24) | confirm  |
| 4 | `modules` | Modules | auto to 16 (raw 0 to 16) | auto (raw 0) |  |
| 5 | `announce` | Announce | 0 = Off, 1 = On | On (raw 1) |  |
| 6 | `extraFrames` | Extra frames | 0 = Off, 1 = On | On (raw 1) |  |

**Inverter** (`inverter`) - Which inverter, so which language CAN speaks. ME3000 Pylon: Pylontech messages, 11-bit IDs, 500 kbit/s - what AntBmsToCan has always sent, proven on a SOFAR ME3000SP set to battery type PYLON. ME3000 GenLi: SOFAR's own 29-bit protocol at 250 kbit/s; set the inverter's battery type to General Lithium. SMILE5: AlphaESS SMILE5, the same 29-bit family at 500 kbit/s. Experimental. Changing this restarts CAN at the new speed straight away.

**Pylon profile** (`canProfile`) - ME3000 Pylon only. Which flavour of Pylontech messages to send. LEGACY: exactly what AntBmsToCan has always sent, quirks and all. Proven on a SOFAR ME3000SP. PYLON_SPEC: follows the Pylontech document to the letter. Not tried on an inverter. Its "PYLON" name and "PN" bytes make the ME3000SP detect a different battery (code 1, not the 4 LEGACY gives), and it may then load that battery's defaults (53.2V charge). Don't use it on a live system until it has been bench tested; if you try it, watch the inverter and its battery settings, and go back to LEGACY if anything changes.

**Flags from BMS** (`flagsFromBms`) - Off: always tell the inverter charging and discharging are allowed. On: allow charging only while the BMS charge MOSFET is on, and discharging only while the discharge MOSFET is on. More protective, but only enable once you've seen your BMS's statuses. Acts in the 29-bit modes (0x0CF100C0). In ME3000 Pylon it only changes 0x35C (PYLON_SPEC), which the ME3000SP ignores - there it has no effect on the inverter; the panel still shows it.

**Type code** (`typeCode`) - 29-bit modes. The battery type code sent in 0x18F212F3 byte 7. 24 = AlphaESS M4856-P (56Ah modules), which a SMILE5 remembers, and gives the inverter's 57.6V charge limit (SMILE5 stops discharging at 48.0V). Codes 3 and 13 make the inverter use 54.0V instead (SMILE5 also 30, 33, 35, with a 45.0V floor). A SMILE5 only knows 2, 3, 13, 16, 24, 27, 30, 33, 34, 35: any other code makes it allow no power at all. ME3000SP: codes other than 24 count each module as 112Ah.

**Modules** (`modules`) - 29-bit modes. How many 56Ah battery modules to tell the inverter there are (0x0CF100C0 byte 6). Auto works it out from the capacity the BMS reports, e.g. 120Ah -> 2. SMILE5: at most 6 are sent (it has 6 module slots); with 1 module it caps the current (50A for type 24).

**Announce** (`announce`) - SMILE5 only. Send the 0x0CF200A0 announce frame each cycle. The SMILE5 sends one back whenever it receives it, which shows on Debugging -> CAN received.

**Extra frames** (`extraFrames`) - SMILE5 only. Also send the lowest and highest cell voltage (0x181E17F3) and the SOC of each module (0x18F30001), which the SMILE5 reads.


## Battery

| Reg | Key | Panel label | Range | Default | Flags |
|---|---|---|---|---|---|
| 7 | `cells` | Cells | 1 to 32 (raw 1 to 32) | 22 (raw 22) | confirm  |
| 8 | `cvlMv` | Charge V/cell | 1000mV to 4500mV (raw 1000 to 4500) | 2618mV (raw 2618) | confirm  |
| 9 | `dvlMv` | Disch V/cell | 1000mV to 4500mV (raw 1000 to 4500) | 1950mV (raw 1950) | confirm  |
| 10 | `cclDa` | Charge A | 0.0A to 500.0A (raw 0 to 5000) | 40.0A (raw 400) | confirm  |
| 11 | `dclDa` | Discharge A | 0.0A to 500.0A (raw 0 to 5000) | 40.0A (raw 400) | confirm  |
| 12 | `soh` | Health | 0% to 100% (raw 0 to 100) | 100% (raw 100) |  |
| 13 | `antPosCharge` | Current sign | 0 = ANT negated, 1 = ANT as is | ANT negated (raw 0) | confirm  |
| 14 | `powerFromBms` | Power reading | 0 = Off, 1 = On | On (raw 1) |  |

**Cells** (`cells`) - Number of cells in series in your battery. Frames from the BMS reporting a different number of cells are rejected, which stops a corrupt frame from changing the charge and discharge voltages sent to the inverter (they scale by cell count).

**Charge V/cell** (`cvlMv`) - Charge Voltage Limit (CVL): the millivolts of one full cell. Multiplied by the cell count to give the maximum pack voltage, e.g. 22 x 2618 = 57.596V, sent as 57.5V (tenths, truncated); the inverter charges up to it and holds it, which is the taper as the pack fills. ME3000 Pylon: cells x this must be 30.0-62.0V or the inverter ignores the whole 0x351 and keeps its old limits (it also clamps it to 46.0-58.9V). In the 29-bit modes the inverter uses its own fixed limit instead (57.6V, or 54.0V for some type codes); AntBmsToCan only steps in, by refusing charge at this voltage, if this is lower.

**Disch V/cell** (`dvlMv`) - Discharge Voltage Limit (DVL): the millivolts of one empty cell. Multiplied by the cell count to give the minimum pack voltage, e.g. 22 x 1950 = 42.900V. ME3000 Pylon: cells x this must be 30.0-62.0V or the inverter ignores the whole 0x351; it clamps it to 45.0-52.0V, so 42.9V acts as 45.0V. In the 29-bit modes the inverter has its own floor (SMILE5 48.0V for type 24, 45.0V for the 54V types; SOFAR 44.5V); AntBmsToCan only steps in if this is higher.

**Charge A** (`cclDa`) - Charge Current Limit (CCL): the most current the inverter may charge at. In the 29-bit modes it is sent as watts (amps x pack volts), which the inverter turns back into amps.

**Discharge A** (`dclDa`) - Discharge Current Limit (DCL): the most current the inverter may draw.

**Health** (`soh`) - State of health sent to the inverter (Pylon 0x355). The ANT BMS doesn't report one.

**Current sign** (`antPosCharge`) - The inverter expects positive current = charging. ANT negated: the ANT reading is negated (how AntBmsToCan has always behaved). ANT as is: sent as the ANT reports it. To check: while the battery is charging, look at ANT current on the BMS page. If it is positive while charging, choose ANT as is.

**Power reading** (`powerFromBms`) - Some BMS firmware reports power as a value. On: use the reading. Off: work it out as volts x amps. Leave on, but if the power shows 0, try off.


## BMS link

| Reg | Key | Panel label | Range | Default | Flags |
|---|---|---|---|---|---|
| 15 | `bmsRequests` | Ask the BMS | 0 = Off, 1 = On | On (raw 1) |  |
| 16 | `bmsRequestMs` | Ask every | 200ms to 10000ms (raw 200 to 10000) | 1000ms (raw 1000) |  |
| 17 | `bmsStaleMs` | Stale after | 2000ms to 60000ms (raw 2000 to 60000) | 10000ms (raw 10000) | confirm  |
| 18 | `bmsGapMs` | Frame gap | 10ms to 500ms (raw 10 to 500) | 50ms (raw 50) |  |
| 19 | `runPin` | Enable pin | 0 = Off, 1 = On | Off (raw 0) | confirm  |

**Ask the BMS** (`bmsRequests`) - Ask the BMS for its status. Only has an effect when the ESP32's TX is wired to the BMS's RX (no ANT display). With a display connected, the display does the asking and we just listen.

**Ask every** (`bmsRequestMs`) - How often to ask the BMS for its status, when asking is on.

**Stale after** (`bmsStaleMs`) - If no valid BMS frame has arrived for this long, stop sending CAN so the inverter fails safe (its own 'lost the BMS' handling) rather than acting on stale numbers.

**Frame gap** (`bmsGapMs`) - A BMS frame takes about 73ms to arrive at 19200 baud. If the line goes quiet for this long part way through a frame, the partial frame is thrown away.

**Enable pin** (`runPin`) - On: only talk to the BMS and send CAN while GPIO13 is held at 3.3V (the old shorting pin). It is pulled down inside, so a disconnected pin means stopped. Off: always run.


## CAN

| Reg | Key | Panel label | Range | Default | Flags |
|---|---|---|---|---|---|
| 20 | `canSendMs` | Send every | 200ms to 2000ms (raw 200 to 2000) | 1000ms (raw 1000) |  |
| 21 | `canAttempts` | Attempts | 1 to 10 (raw 1 to 10) | 3 (raw 3) |  |
| 22 | `canOneShot` | One-shot | 0 = Off, 1 = On | On (raw 1) |  |
| 23 | `canHealthMs` | Health check | 1000ms to 60000ms (raw 1000 to 60000) | 5000ms (raw 5000) |  |
| 24 | `watchdogS` | Watchdog | 5s to 60s (raw 5 to 60) | 8s (raw 8) | restart  |
| 39 | `canController` | Controller | 0 = MCP2515, 1 = ESP32 TWAI, 2 = Auto | Auto (raw 2) | confirm restart  |

**Send every** (`canSendMs`) - How often to send the full set of CAN messages to the inverter. The Pylontech protocol specifies 1 second. At most 2 seconds: the ME3000SP restarts its CAN after 5 missed checks.

**Attempts** (`canAttempts`) - How many times to try each CAN frame before giving up on it for this cycle. A failed frame doesn't stop the others being sent.

**One-shot** (`canOneShot`) - On: the MCP2515 tries each frame exactly once (no automatic hardware retransmission); failures are spotted and retried by Attempts. AntBmsToCan has always used one-shot.

**Health check** (`canHealthMs`) - How often to check the MCP2515 is still configured correctly (it could be reset by a power glitch) and re-initialise it if not. Also logs its error counters.

**Watchdog** (`watchdogS`) - If the battery task (BMS and CAN) stalls for this long, the ESP32 restarts itself. Takes effect after a restart.

**Controller** (`canController`) - Which CAN controller is fitted. MCP2515: the SPI module (MCP2515 + TJA1050), what AntBmsToCan has always used. ESP32 TWAI: the CAN controller inside the ESP32, with a transceiver board (SN65HVD230 at 3.3V, TJA1051, TJA1057...) on GPIO4 (TX) and GPIO33 (RX). Auto: at each start, MCP2515 if one answers, otherwise ESP32 TWAI; the CAN page shows which. Takes effect after a restart, so the two are never on the bus together.


## Device

| Reg | Key | Panel label | Range | Default | Flags |
|---|---|---|---|---|---|
| 25 | `screenOffS` | Screen off | never to 3600s (raw 0 to 3600) | 120s (raw 120) |  |
| 26 | `modbusWrites` | Modbus writes | 0 = Off, 1 = On | On (raw 1) |  |

**Screen off** (`screenOffS`) - Turn the screen off after this long without a key press (0 = never). CAN traffic never keeps it on. The first key press only wakes it.

**Modbus writes** (`modbusWrites`) - Let Modbus TCP clients (e.g. Home Assistant) change settings. Reading is always allowed. Off makes Modbus read-only.


## Debugging

| Reg | Key | Panel label | Range | Default | Flags |
|---|---|---|---|---|---|
| 27 | `logLevel` | Log level | 0 = None, 1 = Errors, 2 = Info, 3 = Debug | Info (raw 2) |  |
| 28 | `testBattery` | Test battery | 0 = Off, 1 = On | Off (raw 0) | confirm not kept |
| 29 | `testSoc` | Test SOC | 0% to 100% (raw 0 to 100) | 99% (raw 99) | not kept |
| 30 | `testCurrentDa` | Test current | -200.0A to 200.0A (raw -2000 to 2000) | -4.3A (raw -43) | not kept |
| 31 | `testCellMv` | Test cell V | 1000mV to 4500mV (raw 1000 to 4500) | 2545mV (raw 2545) | not kept |
| 32 | `testSpreadMv` | Test spread | 0mV to 1000mV (raw 0 to 1000) | 73mV (raw 73) | not kept |
| 33 | `testTempC` | Test temp | -30C to 90C (raw -30 to 90) | 17C (raw 17) | not kept |
| 34 | `testChgMos` | Test chg MOS | 0 = Off, 1 = On | On (raw 1) | not kept |
| 35 | `testDisMos` | Test dis MOS | 0 = Off, 1 = On | On (raw 1) | not kept |
| 36 | `pauseCan` | Pause CAN | 0 = Off, 1 = On | Off (raw 0) | confirm not kept |
| 37 | `s5Status` | S5 status frm | 0 = Off, 1 = On | Off (raw 0) | not kept |
| 38 | `s5StatusValue` | S5 status val | 0 to 255 (raw 0 to 255) | 0 (raw 0) | not kept |
| 40 | `listenOnly` | Listen only | 0 = Off, 1 = On | Off (raw 0) | confirm not kept |

**Log level** (`logLevel`) - How much to write to the USB serial port and the network log (nc <name>.local 23). Errors: problems only. Info: plus one line per CAN cycle. Debug: every BMS frame and every CAN frame sent and received - useful when setting up, too chatty to leave on.

**Test battery** (`testBattery`) - Pretend to be an ANT BMS: a complete frame built from the Test values below (cell count from the Cells setting) is fed through the normal checks once a second, and real BMS frames are ignored. For bench testing an inverter with no battery. The screen shows T. Always off after a restart.

**Test SOC** (`testSoc`) - Test battery: state of charge.

**Test current** (`testCurrentDa`) - Test battery: current, positive = charging (as the inverter will see it).

**Test cell V** (`testCellMv`) - Test battery: average cell voltage. The pack voltage follows from it and the cell count.

**Test spread** (`testSpreadMv`) - Test battery: highest cell minus lowest cell.

**Test temp** (`testTempC`) - Test battery: cell temperature. The MOSFET reads 3C warmer and the balancer 2C.

**Test chg MOS** (`testChgMos`) - Test battery: charge MOSFET on or off.

**Test dis MOS** (`testDisMos`) - Test battery: discharge MOSFET on or off.

**Pause CAN** (`pauseCan`) - Stop sending CAN to the inverter, as if the BMS had gone quiet, to see how the inverter copes. Frames from the inverter are still received. Always off after a restart.

**S5 status frm** (`s5Status`) - SMILE5 experiment, keep off: also send 0x185717F3. Byte 0 feeds the SMILE5's "CloseMOS" recovery - its 0x0CF200C0 AA / 55 frames ask a sleeping AlphaESS battery to switch its MOSFETs on, which an ANT BMS can't do. It is not a start-up gate, and it can't fire anyway while the alarm frame 0x18F214F3 is all zero, as AntBmsToCan sends it.

**S5 status val** (`s5StatusValue`) - SMILE5 experiment: the value of byte 0 in 0x185717F3.

**Listen only** (`listenOnly`) - Receive only: send nothing and acknowledge nothing, so the box can sit on another system's CAN bus (e.g. a real AlphaESS battery and inverter) without disturbing it, and log every frame on CAN received. Pick the bus's speed with the Inverter setting. Use without the termination jumper. Always off after a restart.

