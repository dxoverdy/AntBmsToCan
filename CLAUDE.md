# AntBmsToCan - notes for development

Start with README.md for what the device does, the hardware, wiring and flashing.  This file is the
background a developer (or AI assistant) needs that the README doesn't cover.

## Status (2026-12-21, v3.0.0)
- **Live in production** at Dan's dad's: SOFAR ME3000SP (battery type PYLON), 22S LTO pack, ANT BMS with
  its own display (we only listen).  That box runs the v2 code; v3 hasn't been flashed to it yet.
- v3 is a rebuild on AlphaRTU2TCP's platform (pioarduino 55.03.313 / Arduino core 3.3): front panel,
  web panel + JSON API, Modbus TCP, network log, OTA, settings in flash, three inverter modes, test
  battery.  MQTT removed (its reconnects could block).
- Builds cleanly (`pio run -e esp32`, -Wall -Wextra, no warnings).  Home Assistant access (token in the Mac
  Keychain, SSH to the Pi) is the same as AlphaRTU2TCP's - see the assistant's private notes.  Unit tests pass (`pio test -e native`,
  18 tests).  Panel screens rendered from the real Ui.cpp (`tools/panel-sim/build.sh`).
- **Not yet run on hardware.**  Dan is building a new board: ESP32 + **SN65HVD230 3.3 V transceiver board on
  TWAI** (the ESD-protected one, `Pics/61VDr9bVHWL...avif`, 120 ohm `121` fitted; 10k pull-up CTX-3V3) +
  SH1106 + 7-key pad (Dan, 2026-12-21: build and document for that board; keep the MCP2515 code and docs
  current).  Next: first power-up (docs/hardware.md checklist), then the SMILE5 bench test
  (docs/inverter-modes.md) with the test battery - the SMILE5 at hand is a bare unit with no battery.
- A local commit `bcdc3f6` is the v2 PlatformIO baseline (restore point).  Nothing pushed since.

## The rule that matters
**CAN to the inverter is safety-critical.**  If it drops the inverter faults; if it's wrong the battery is
mis-charged.  So:
- ME3000 Pylon / LEGACY must stay byte-for-byte what has run since 2023.  `src/PylonCan.cpp` is
  untouched; `test_pylon_legacy_is_unchanged` pins the bytes.  Ask Dan before changing anything the
  inverter sees in that mode.
- MCP2515 + MCP_CAN stay supported (Dan, 2026-11-13): the live box uses them.  The v3 board uses TWAI +
  SN65HVD230 (Dan, 2026-12-21).  `canController` defaults to **Auto**: MCP2515 if one answers an SPI
  probe at start-up (reset -> CANSTAT config mode, CNF1 0x55/0xAA read back), else TWAI - so the live box
  needs no setting change when it gets v3.
- Nothing outside the battery task may block it, and it must never wait for WiFi.

## Design decisions
- **Battery task** (`src/Battery.cpp`): FreeRTOS task "battery", core 1, priority 5 (Arduino loop is 1),
  `vTaskDelay(1)` per pass, subscribed to the task watchdog (setting, default 8 s).  Owns the UART2 BMS
  link, SPI/MCP2515 and the test battery.  Publishes a snapshot under a portMUX spinlock; everyone else
  copies (`battery::snapshot()`, `lastCycle()`, `received()`).  Started in setup() before WiFi.
  Last resort: restarts if the main loop hasn't run for 5 minutes.
- **CAN controller** (`src/CanBus.cpp`): MCP2515, ESP32 TWAI or Auto (default), setting `canController`
  (restart to apply, so both are never on the bus).  `holdTwaiTxRecessive()` drives GPIO4 high first thing
  in setup() and after twai_driver_uninstall: GPIO4 is pulled down at reset and the SN65HVD230's own
  TX pull-up (~30 uA) only reaches ~1 V against it, so otherwise the bus can be held dominant (also in safe mode, where CAN never starts).  TWAI uses ESP-IDF's legacy `driver/twai.h` (errata
  fixes on in the core's sdkconfig), always single-shot (`ss`), result from TX_SUCCESS / TX_FAILED alerts,
  20 ms wait then the queue is cleared; bus-off -> twai_initiate_recovery, STOPPED -> twai_start.  Pins
  GPIO4 TX / GPIO33 RX.  Listen-only (volatile setting) on both: MCP_LISTENONLY / TWAI_MODE_LISTEN_ONLY.
  NXP transceivers (TJA1050/1051/1057) need 5 V VCC; single-VCC boards are 5 V logic -> shifter on TX and RX.
- **MCP2515 code** is the v2 code moved: one-shot send, then read TXBnCTRL ourselves (MCP_CAN reports
  CAN_OK in one-shot mode whether or not it worked), cancel stuck TX buffers, health check CANSTAT /
  CANCTRL.  Init failure now retries every 2 s (no restart loop); MCP_ANY receives std + ext IDs.
  Inverter / one-shot setting changes re-initialise it live.
- **Settings** (`src/Settings.cpp`): ONE table (key, label, help text, type, range, step, default from
  config.h, decimals, unit, flags) drives the panel menu, web settings, `/api/settings` and Modbus
  holding registers.  **Enum position = Modbus register: only append.**  Values are int32, saved with
  Preferences only when not the default (default = key removed, so config.h changes take effect).
  Debugging settings are SF_VOLATILE: never saved, so a test battery / paused CAN can't survive a restart.
  The battery task reads values directly (aligned 32-bit reads are atomic); only the main loop writes.
- **29-bit encoder** (`src/LithiumCan.cpp`) serves ME3000 General Lithium (250 k, 4 frames) and SMILE5
  (500 k, + cells, per-module SOC, 0x0CF200A0 announce, optional 0x185717F3).  Proven vs inferred is
  spelled out in docs/inverter-modes.md.  Inferences: 0x0CF100C0 d1-2 / d3-4 are discharge / charge
  POWER in W (the SOFAR does W*1000/CAPREF -> 0.01 A); 0x18F212F3 d7 is the AlphaESS battery type code
  (0x18 = 24 = M4856-P, the code the bench SMILE5 reports).  These inverters fix their own CVL
  (57.6 / 54.0 V), so CVL/DVL are enforced by dropping the charge/discharge flag, 0.3 V hysteresis.
- **Test battery** (`src/TestBattery.cpp`): builds a full valid ANT frame from the captured 22S frame +
  adjustable values; fed through the real parser.  Switching it on/off clears the latest status, so
  data from one source never goes out after switching to the other.
- **Panel / Net / NetLog / Display / Buttons / WebPanel / ModbusTcp framing** are AlphaRTU2TCP's
  (Dec 2026), duplicated not shared.  Net.cpp, NetLog.cpp, Display.cpp, Buttons.cpp are verbatim
  copies; keep them in step if a bug is fixed in one project.
- **Logging**: runtime level (setting `logLevel`), LOGE/LOGF at Errors, LOGI Info, LOGD Debug.  The
  INFO per-cycle line is the same format as v2.
- **Modbus TCP**: input registers built from a snapshot per request; holding = settings; writes need
  `modbusWrites`; multi-writes all-or-nothing.  No confirm possible - documented.
- Pins are AlphaRTU2TCP's for the panel.  MCP2515 INT dropped from pins (GPIO26 is LEFT).
- 30-pin DevKit V1 (USB-C or micro-USB) and 38-pin DevKitC boards both work, same GPIOs; docs/hardware.md
  has a wiring table per board (positions from AlphaRTU2TCP's verified pin orders).  Diagrams are
  generated: `python3 docs/make_pinouts.py` (pinout/wiring 30 and 38 pin), `python3
  docs/make_can_diagrams.py` (can-sn65hvd230, can-mcp2515, can-bus).  Re-run after any pins.h change.
- GPIO4 (TWAI TX) isn't a strapping pin but has a pull-down at reset; the only pins high at reset (0, 5,
  15) are taken, so the fix is the 10k pull-up + holdTwaiTxRecessive(), not a different pin.
- BMS serial lines have a 3.5k series resistor each (original build).

## Known limitations / ideas
- The ANT frame parser doesn't backtrack inside a false header (noise ending `AA 55` costs that frame).
  Harmless on a real line (quiet between frames); a KMP-style fallback would fix it.  v2 code, left alone.
- SMILE5 0x0CF200C0 AA/55 is its "CloseMOS" recovery for a sleeping AlphaESS battery, not a start-up
  handshake; it can't fire while our 0x18F214F3 is all zero.  Keep the 0x185717F3 experiment off.
  Open bench questions are listed in docs/inverter-modes.md (*Cross-checked against both firmwares*).
- TWAI support is written but untested on hardware.  (Dan also has a CJMCU-1051 and a small NXP "A1056/8 /G"
  board, both 5 V, which failed with Sandeep Mistry's library in ~2024.)
- Roles (Dan, 2026-12-21): the ANT BMS protects the cells, the inverter is the charger (it holds its
  voltage limit - that's the taper), AntBmsToCan only translates.  No charge algorithm of our own.  In
  29-bit modes the CVL/DVL backstop only acts when tighter than the inverter's fixed 57.6/54.0 V and
  floor (SMILE5 48.0 V for type 24 / 45.0 V for the 54 V types; SOFAR GenLi 44.5 V; 100 mV margin) -
  for the 22S LTO pack it never acts.
- SMILE5 sockets (bench unit, left to right): DRED - METER - LAN - BMS - CAN/RS485 (Dan, checked
  2026-12-21).  BMS = battery CAN: pin 4 CAN1_H, 5 CAN1_L (blue pair), 2/7 RS485 (manual 6.6.3).
  CAN/RS485 = the manual's RS485 socket: 4 = B, 5 = A, which is AlphaRTU2TCP's wiring.  No ground pin.
  Meter check before connecting: ~120 ohm off, ~0 V on (RS485 shows a few volts).  The B3 has separate CAN
  and RS485 sockets; its CAN pins are unchecked.  The B3 sniff is a last resort only.
- The ME3000SP clamps 0x351 DVL to 45.0-52.0 V (PYLON handler 0x50340), so our 42.9 V acts as 45.0 V there.
- Contract cross-check (2026-12-21): four agents (ME3000SP Pylon, ME3000SP GenLi, SMILE5, AntBmsToCan)
  argued the code against the decompiled firmwares and all signed off; results in docs/inverter-modes.md.
  Outcomes: 29-bit modes send 7 "nothing allowed / 0 W" cycles when the BMS goes stale, then go silent
  (Pylon still goes silent at once); SMILE5 modules capped at 6 and its 54 V group is 3/13/30/33/35;
  29-bit current clamped to +/-327.6 A; Send every max 2 s; TWAI bus-off recovery after an all-failed
  cycle; MCP2515 rxBuf 16.  **PYLON_SPEC makes the ME3000SP detect battery code 1 (LEGACY gives 4) and
  may load code 1's defaults (53.2 V) - not on the live box until bench tested.**  0x35C is ignored by
  the ME3000SP, so Flags from BMS does nothing in Pylon mode.  Never add 0x30F.
  docs/battery-limits.md explains all the limits in plain English for Dan's dad (he builds batteries; he
  set AntBmsToCan's limits just inside his ANT BMS's own).
- AlphaESS battery identity frames: type (0x18F212F3 d7) and module count (0x0CF100C0 d6) confirmed
  against Dan's SMILE-B3 registers; BMS version / SOH / serials unknown.

## Testing
- `pio test -e native`: AntBms decoder, PylonCan (LEGACY bytes pinned), LithiumCan (field by field,
  power round trip through the inverter's sum, cut-offs), TestBattery.  Test files include the .cpp
  files directly (`test_build_src = no`).
- `tools/panel-sim/build.sh`: compiles the real Ui.cpp + Settings.cpp + encoders on the Mac, plays a
  key-press tour, renders docs/panel/*.png + tour.gif, and regenerates docs/settings.md from the table.
  Needs Pillow: `PYTHON=/path/to/venv/bin/python tools/panel-sim/build.sh`.  Re-run after any change to
  Ui.cpp or a setting's text.
- On the bench, an assistant can drive the box over the web API: `/api/settings` (e.g. `testBattery=1`,
  `inverter=2`), `/api/key?k=` + `/api/screen` to walk the real menus, `/api/can`, `/api/status`; and
  read the log with `nc AntBmsToCan.local 23` (keep nc's input open - Arduino treats a half-closed
  socket as gone).  Login admin + the OTA password from include/secrets.h: read it into a shell
  variable, never print it.

## Gotchas
- **The PlatformIO VS Code extension regenerates the top-level `.gitignore`** and can drop the
  `include/secrets.h` rule; `include/.gitignore` also ignores it.  Check staged changes for secrets.
  `include/secrets.h` was copied from AlphaRTU2TCP (same built-in WiFi and OTA password).
- The v2 -> v3 upgrade changes the partition table (min_spiffs, for OTA): the first v3 flash must be USB.
- Old main.cpp in git history (and the pre-2026 .ino) contains a WiFi SSID and an MQTT username/password.
- First pioarduino install can fail with `VCSBaseException ... tool-xtensa-esp-elf-gdb`: delete the stray
  `~/.platformio/packages/xtensa-esp-elf-gdb` folder and build again.
- With nothing on the CAN bus, every frame fails (no ACK) - "Sending!" on the CAN page is expected then.
