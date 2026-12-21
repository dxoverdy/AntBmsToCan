/*
config.h - build-time settings and the DEFAULT value of every setting.

Every setting below the "Defaults" line can be changed without rebuilding: on the front panel
(Menu -> ...), the web panel / web API, or Modbus TCP.  Changes are kept in flash and survive a
restart and a firmware update.  The values here are only used:
	- on a board that has never been set up, and
	- for any setting you put back to its default (web API: POST /api/settings?reset=<key>).
The same explanations are shown on the OLED when you open a setting (src/Settings.cpp).

Credentials live in secrets.h (copy secrets.h.example).  GPIOs live in pins.h.
*/
#pragma once

#include <stdint.h>

// Firmware version, shown on the display, the web panel and in the boot log.
#define FW_VERSION "v3.0.0"

// Product name in the log banner and the web page title.
#define PRODUCT_NAME "AntBmsToCan"

// Default device name: hostname and mDNS name (<name>.local) for OTA and the web panel.  It can be
// changed on the panel (WiFi -> Name) or the web panel; WiFi -> Clear puts it back to this.
// If you need more than one AntBmsToCan on your network, give them unique names.
#define DEVICE_NAME "AntBmsToCan"


// =============================================================================================
// Defaults
// =============================================================================================

// ---------------------------------------------------------------------------------------------
// Inverter
// ---------------------------------------------------------------------------------------------
// Which inverter, and so which language, CAN speaks:
//   0  ME3000SP Pylon            Pylontech messages, 11-bit IDs, 500 kbit/s.  What AntBmsToCan has
//                                always sent; proven on a SOFAR ME3000SP set to battery type "PYLON".
//   1  ME3000SP General Lithium  SOFAR's own 29-bit protocol at 250 kbit/s (battery type
//                                "General Lithium").  See docs/inverter-modes.md.
//   2  SMILE5                    AlphaESS SMILE5: the same 29-bit family at 500 kbit/s.  Experimental.
constexpr uint8_t DEFAULT_INVERTER = 0;

// ME3000SP Pylon only.  Which flavour of Pylontech messages to send.  See the README for a byte by
// byte comparison.
//   0  LEGACY      Exactly what AntBmsToCan has always sent.  Proven on a SOFAR ME3000SP.
//   1  PYLON_SPEC  Follows the Pylontech document to the letter.
constexpr uint8_t DEFAULT_CAN_PROFILE = 0;

// false - always tell the inverter charging and discharging are allowed.
// true  - allow charging only while the BMS charge MOSFET is on, and discharging only while the
//         discharge MOSFET is on.  More protective, but only enable once you've seen your BMS's
//         statuses.  Used by PYLON_SPEC (0x35C) and the 29-bit modes (0x0CF100C0).
constexpr bool DEFAULT_ENABLE_FLAGS_FROM_BMS = false;

// 29-bit modes.  The battery type code sent in 0x18F212F3 byte 7.  24 = AlphaESS M4856-P (56Ah
// modules), which is what a SMILE5 remembers and gives a 57.6V charge limit.  Codes 3 and 13 make
// the inverter use 54.0V instead.
constexpr uint8_t DEFAULT_BATTERY_TYPE_CODE = 24;

// 29-bit modes.  How many 56Ah modules to tell the inverter the battery has (0x0CF100C0 byte 6).
// 0 = work it out from the capacity the BMS reports.
constexpr uint8_t DEFAULT_MODULES = 0;

// SMILE5 only.  Send the 0x0CF200A0 "announce" frame each cycle (the SMILE5 answers it).
constexpr bool DEFAULT_SMILE5_ANNOUNCE = true;

// SMILE5 only.  Also send cell voltages (0x181E17F3) and per-module SOC (0x18F30001).
constexpr bool DEFAULT_SMILE5_EXTRA_FRAMES = true;

// ---------------------------------------------------------------------------------------------
// Battery
// ---------------------------------------------------------------------------------------------
// Number of cells in series in your battery.
// Frames from the BMS reporting a different number of cells are rejected, which prevents a corrupt
// frame from changing the charge/discharge voltages sent to the inverter (they scale by cell count).
constexpr uint8_t DEFAULT_CELL_COUNT = 22;

// "Charge Voltage Limit (CVL)"
// This is the millivolts representing max charge of an individual cell.
// For example, this was built for an LTO setup of 22 in series, where the max voltage per cell was
// requested at 2.618V.  The number here is multiplied by the cell count to give a maximum voltage.
// i.e. 22 * 2618 = 57596 / 1000 = 57.596 V, sent to the inverter as 57.5 V (tenths of a volt, truncated)
// The inverter charges up to this and holds it (the taper as the pack fills).  In the 29-bit modes
// the inverter uses its own fixed 57.6V (54.0V for type codes 3/13) instead; AntBmsToCan only steps
// in, by refusing charge at this voltage, if this setting is lower than the inverter's own.
constexpr uint16_t DEFAULT_CVL_MILLIVOLTS = 2618;

// "Discharge Voltage Limit (DVL)"
// This is the millivolts representing min charge of an individual cell.
// For example, this was built for an LTO setup of 22 in series, where the min voltage per cell was
// requested at 1.950V.  The number here is multiplied by the cell count to give a minimum voltage.
// i.e. 22 * 1950 = 42900 / 1000 = 42.900 V
constexpr uint16_t DEFAULT_DVL_MILLIVOLTS = 1950;

// "Charge Current Limit (CCL)"
// This is the max charge current in 0.1A (tenths) of an amp.  i.e. 400 = 40A
constexpr int16_t DEFAULT_CCL_DECIAMPS = 400;

// "Discharge Current Limit (DCL)"
// This is the max discharge current in 0.1A (tenths) of an amp.  i.e. 400 = 40A
constexpr int16_t DEFAULT_DCL_DECIAMPS = 400;

// State of health sent to the inverter, %.  (The ANT BMS doesn't report one.)
constexpr uint8_t DEFAULT_SOH_PERCENT = 100;

// The inverter expects positive current = charging.
// false - the ANT reading is negated (how AntBmsToCan has always behaved)
// true  - the ANT reading is sent as is
// To check: when the battery is charging, look at "ANT current" on the BMS status page.
// If it is positive while charging, set this to true.
constexpr bool DEFAULT_ANT_CURRENT_POSITIVE_IS_CHARGE = false;

// The BMS may run a later firmware which exposes power as a value.
// false - use voltage * current to derive power.  true - use the reading.
// I'd leave as true but if you get no power, try swapping to false.
constexpr bool DEFAULT_POWER_FROM_BMS = true;

// ---------------------------------------------------------------------------------------------
// BMS link
// ---------------------------------------------------------------------------------------------
// Ask the BMS for its status.  Only has an effect when the ESP32's TX is wired to the BMS's RX
// (i.e. no ANT display).  With a display connected, the display does the asking and we just listen.
constexpr bool DEFAULT_BMS_SEND_REQUESTS = true;
constexpr uint16_t DEFAULT_BMS_REQUEST_MS = 1000;

// If no valid BMS frame has been received for this long, stop sending CAN so the inverter fails safe.
constexpr uint16_t DEFAULT_BMS_STALE_MS = 10000;

// A BMS frame takes ~73ms to arrive at 19200 baud with no gaps.  If the line goes quiet for this long
// part way through a frame, the partial frame is thrown away.
constexpr uint16_t DEFAULT_BMS_FRAME_GAP_MS = 50;

// Only talk to the BMS and send CAN while GPIO13 is held at 3.3V (the old USE_SHORTING_PIN).
// The pin is pulled down internally, so leaving it disconnected means "off".
constexpr bool DEFAULT_RUN_ENABLE_PIN = false;

// ---------------------------------------------------------------------------------------------
// CAN
// ---------------------------------------------------------------------------------------------
// How frequently to send the CAN messages to the inverter.  The Pylontech protocol specifies 1 second.
constexpr uint16_t DEFAULT_CAN_SEND_MS = 1000;

// How many times to try each CAN frame before giving up on it for this cycle.
constexpr uint8_t DEFAULT_CAN_SEND_ATTEMPTS = 3;

// One shot mode: the MCP2515 tries each frame exactly once (no automatic hardware retransmission).
// AntBmsToCan has always used one shot mode; failures are detected and retried by the attempts above.
constexpr bool DEFAULT_CAN_ONE_SHOT = true;

// How frequently to check the MCP2515 is still configured correctly (and re-initialise it if not).
constexpr uint16_t DEFAULT_CAN_HEALTH_MS = 5000;

// Which CAN controller is fitted (applies after a restart):
//   0  MCP2515     the SPI module (MCP2515 + TJA1050) - what AntBmsToCan has always used
//   1  ESP32 TWAI  the ESP32's own CAN controller with a transceiver board (e.g. an SN65HVD230 at 3.3 V)
//                  on PIN_TWAI_TX / PIN_TWAI_RX (include/pins.h).  See docs/can-hardware.md.
//   2  Auto        at each start, looks for an MCP2515 on the SPI pins: MCP2515 if one answers, otherwise
//                  ESP32 TWAI.  So a v2 box (MCP2515) and the new board (SN65HVD230) both work as flashed.
constexpr uint8_t DEFAULT_CAN_CONTROLLER = 2;

// If the battery task stalls for this long, the ESP32 restarts itself.  Applies after a restart.
constexpr uint8_t DEFAULT_WATCHDOG_SECONDS = 8;

// ---------------------------------------------------------------------------------------------
// Device
// ---------------------------------------------------------------------------------------------
// Screen off after this many seconds without a key press (0 = never).  CAN traffic never keeps it on.
constexpr uint16_t DEFAULT_SCREEN_TIMEOUT_SECONDS = 120;

// Let Modbus TCP clients (e.g. Home Assistant) change settings.  Reading is always allowed.
constexpr bool DEFAULT_MODBUS_WRITES = true;

// How much to write to the log (USB serial and the network log on port 23).
//   0 None, 1 Errors, 2 Info (a one line summary per CAN cycle), 3 Debug (every BMS frame and CAN frame)
constexpr uint8_t DEFAULT_LOG_LEVEL = 2;


// =============================================================================================
// Build-time only
// =============================================================================================

// MCP2515 module crystal.  Almost all of the blue MCP2515/TJA1050 modules have 8MHz (printed on the
// silver can).  If yours says 16.000, change this to MCP_16MHZ.
#define MCP2515_CRYSTAL MCP_8MHZ

// Restart the device every N hours, or 0 to never.
constexpr uint32_t FORCE_RESTART_HOURS = 0;

// Restart if WiFi has been down this long (0 = never) - only if WiFi worked since this start and no
// key has been pressed for 5 minutes.  The battery side doesn't need WiFi; this only unsticks it.
constexpr uint32_t WIFI_DOWN_RESTART_MINUTES = 30;

// If the main loop (panel, WiFi, web, Modbus) hasn't run for this long, restart.  The battery task
// keeps CAN going whatever the main loop is doing, so this is only a last resort.
constexpr uint32_t MAIN_LOOP_STALL_RESTART_SECONDS = 300;

// If the firmware crashes this many times in a row shortly after boot, start in safe mode:
// WiFi + OTA only (no CAN), so a bad build can be replaced without a USB cable.
constexpr uint8_t SAFE_MODE_CRASH_THRESHOLD = 3;
// Uptime after which a boot is considered good and the crash counter is cleared.
constexpr uint32_t SAFE_MODE_STABLE_SECONDS = 60;

// Log readable over WiFi: nc <device name>.local 23.  Read-only.  The history (start-up messages
// included) is sent first when you connect.
constexpr bool ENABLE_NETWORK_LOG = true;
constexpr uint16_t NETWORK_LOG_PORT = 23;
constexpr size_t NETWORK_LOG_HISTORY_BYTES = 6144;

// Web panel (src/WebPanel.h): http://<device name>.local/ - the live screen with its buttons, all the
// settings with their explanations, WiFi and firmware upload, plus a JSON API.  Login: user
// WEB_USER, password OTA_PASSWORD from secrets.h (define WEB_PASSWORD there to use a different one).
// Plain HTTP: home network only.
constexpr bool ENABLE_WEB_PANEL = true;
constexpr uint16_t WEB_PORT = 80;
#define WEB_USER "admin"

// Modbus TCP (src/ModbusTcp.h): every BMS reading, CAN counter and setting, for Home Assistant.
// Register map: docs/modbus.md.  Writes to settings need the "Modbus writes" setting on.
constexpr bool ENABLE_MODBUS_TCP = true;
constexpr uint16_t MODBUS_TCP_PORT = 502;
constexpr uint8_t MODBUS_TCP_MAX_CLIENTS = 4;

// Keypad and OLED.  The firmware runs fine without either fitted.
constexpr bool ENABLE_BUTTONS = true;
