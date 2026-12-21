#include "Settings.h"

#include <Arduino.h>
#include <Preferences.h>
#include <string.h>

#include "config.h"
#include "Log.h"

volatile uint8_t logcfg::level = DEFAULT_LOG_LEVEL;

namespace
{
	const char* const INVERTERS[] = { "ME3000 Pylon", "ME3000 GenLi", "SMILE5" };
	const char* const PROFILES[] = { "LEGACY", "PYLON_SPEC" };
	const char* const SIGNS[] = { "ANT negated", "ANT as is" };
	const char* const LOG_LEVELS[] = { "None", "Errors", "Info", "Debug" };
	const char* const CONTROLLERS[] = { "MCP2515", "ESP32 TWAI", "Auto" };

	// clang-format off
	const SettingInfo TABLE[SETTING_COUNT] = {
		// ---- Inverter ------------------------------------------------------------------------
		{ "inverter", "Inverter",
		  "Which inverter, so which language CAN speaks. "
		  "ME3000 Pylon: Pylontech messages, 11-bit IDs, 500 kbit/s - what AntBmsToCan has always sent, "
		  "proven on a SOFAR ME3000SP set to battery type PYLON. "
		  "ME3000 GenLi: SOFAR's own 29-bit protocol at 250 kbit/s; set the inverter's battery type to "
		  "General Lithium. "
		  "SMILE5: AlphaESS SMILE5, the same 29-bit family at 500 kbit/s. Experimental. "
		  "Changing this restarts CAN at the new speed straight away.",
		  SettingType::choice, 0, 2, 1, DEFAULT_INVERTER, 0, "", INVERTERS, SF_CONFIRM },
		{ "canProfile", "Pylon profile",
		  "ME3000 Pylon only. Which flavour of Pylontech messages to send. "
		  "LEGACY: exactly what AntBmsToCan has always sent, quirks and all. Proven on a SOFAR ME3000SP. "
		  "PYLON_SPEC: follows the Pylontech document to the letter. Not tried on an inverter. Its "
		  "\"PYLON\" name and \"PN\" bytes make the ME3000SP detect a different battery (code 1, not the 4 "
		  "LEGACY gives), and it may then load that battery's defaults (53.2V charge). Don't use it on a "
		  "live system until it has been bench tested; if you try it, watch the inverter and its battery "
		  "settings, and go back to LEGACY if anything changes.",
		  SettingType::choice, 0, 1, 1, DEFAULT_CAN_PROFILE, 0, "", PROFILES, SF_CONFIRM },
		{ "flagsFromBms", "Flags from BMS",
		  "Off: always tell the inverter charging and discharging are allowed. "
		  "On: allow charging only while the BMS charge MOSFET is on, and discharging only while the "
		  "discharge MOSFET is on. More protective, but only enable once you've seen your BMS's statuses. "
		  "Acts in the 29-bit modes (0x0CF100C0). In ME3000 Pylon it only changes 0x35C (PYLON_SPEC), "
		  "which the ME3000SP ignores - there it has no effect on the inverter; the panel still shows it.",
		  SettingType::onOff, 0, 1, 1, DEFAULT_ENABLE_FLAGS_FROM_BMS, 0, "", nullptr, SF_CONFIRM },
		{ "typeCode", "Type code",
		  "29-bit modes. The battery type code sent in 0x18F212F3 byte 7. "
		  "24 = AlphaESS M4856-P (56Ah modules), which a SMILE5 remembers, and gives the inverter's "
		  "57.6V charge limit (SMILE5 stops discharging at 48.0V). Codes 3 and 13 make the inverter use "
		  "54.0V instead (SMILE5 also 30, 33, 35, with a 45.0V floor). A SMILE5 only knows 2, 3, 13, 16, "
		  "24, 27, 30, 33, 34, 35: any other code makes it allow no power at all. ME3000SP: codes other "
		  "than 24 count each module as 112Ah.",
		  SettingType::number, 0, 255, 1, DEFAULT_BATTERY_TYPE_CODE, 0, "", nullptr, SF_CONFIRM },
		{ "modules", "Modules",
		  "29-bit modes. How many 56Ah battery modules to tell the inverter there are (0x0CF100C0 "
		  "byte 6). Auto works it out from the capacity the BMS reports, e.g. 120Ah -> 2. "
		  "SMILE5: at most 6 are sent (it has 6 module slots); with 1 module it caps the current (50A "
		  "for type 24).",
		  SettingType::number, 0, 16, 1, DEFAULT_MODULES, 0, "", nullptr, 0 },
		{ "announce", "Announce",
		  "SMILE5 only. Send the 0x0CF200A0 announce frame each cycle. The SMILE5 sends one back "
		  "whenever it receives it, which shows on Debugging -> CAN received.",
		  SettingType::onOff, 0, 1, 1, DEFAULT_SMILE5_ANNOUNCE, 0, "", nullptr, 0 },
		{ "extraFrames", "Extra frames",
		  "SMILE5 only. Also send the lowest and highest cell voltage (0x181E17F3) and the SOC of "
		  "each module (0x18F30001), which the SMILE5 reads.",
		  SettingType::onOff, 0, 1, 1, DEFAULT_SMILE5_EXTRA_FRAMES, 0, "", nullptr, 0 },

		// ---- Battery -------------------------------------------------------------------------
		{ "cells", "Cells",
		  "Number of cells in series in your battery. Frames from the BMS reporting a different "
		  "number of cells are rejected, which stops a corrupt frame from changing the charge and "
		  "discharge voltages sent to the inverter (they scale by cell count).",
		  SettingType::number, 1, 32, 1, DEFAULT_CELL_COUNT, 0, "", nullptr, SF_CONFIRM },
		{ "cvlMv", "Charge V/cell",
		  "Charge Voltage Limit (CVL): the millivolts of one full cell. Multiplied by the cell count "
		  "to give the maximum pack voltage, e.g. 22 x 2618 = 57.596V, sent as 57.5V (tenths, "
		  "truncated); the inverter charges up to it and holds it, which is the taper as the pack fills. "
		  "ME3000 Pylon: cells x this must be 30.0-62.0V or the inverter ignores the whole 0x351 and "
		  "keeps its old limits (it also clamps it to 46.0-58.9V). "
		  "In the 29-bit modes the inverter uses its own fixed limit instead (57.6V, or 54.0V for some type "
		  "codes); AntBmsToCan only steps in, by refusing charge at this voltage, if this is lower.",
		  SettingType::number, 1000, 4500, 1, DEFAULT_CVL_MILLIVOLTS, 0, "mV", nullptr, SF_CONFIRM },
		{ "dvlMv", "Disch V/cell",
		  "Discharge Voltage Limit (DVL): the millivolts of one empty cell. Multiplied by the cell "
		  "count to give the minimum pack voltage, e.g. 22 x 1950 = 42.900V. ME3000 Pylon: cells x this "
		  "must be 30.0-62.0V or the inverter ignores the whole 0x351; it clamps it to 45.0-52.0V, so "
		  "42.9V acts as 45.0V. In the 29-bit modes the inverter has its own floor (SMILE5 48.0V for type "
		  "24, 45.0V for the 54V types; SOFAR 44.5V); AntBmsToCan only steps in if this is higher.",
		  SettingType::number, 1000, 4500, 1, DEFAULT_DVL_MILLIVOLTS, 0, "mV", nullptr, SF_CONFIRM },
		{ "cclDa", "Charge A",
		  "Charge Current Limit (CCL): the most current the inverter may charge at. "
		  "In the 29-bit modes it is sent as watts (amps x pack volts), which the inverter turns back into amps.",
		  SettingType::number, 0, 5000, 5, DEFAULT_CCL_DECIAMPS, 1, "A", nullptr, SF_CONFIRM },
		{ "dclDa", "Discharge A",
		  "Discharge Current Limit (DCL): the most current the inverter may draw.",
		  SettingType::number, 0, 5000, 5, DEFAULT_DCL_DECIAMPS, 1, "A", nullptr, SF_CONFIRM },
		{ "soh", "Health",
		  "State of health sent to the inverter (Pylon 0x355). The ANT BMS doesn't report one.",
		  SettingType::number, 0, 100, 1, DEFAULT_SOH_PERCENT, 0, "%", nullptr, 0 },
		{ "antPosCharge", "Current sign",
		  "The inverter expects positive current = charging. "
		  "ANT negated: the ANT reading is negated (how AntBmsToCan has always behaved). "
		  "ANT as is: sent as the ANT reports it. To check: while the battery is charging, look at "
		  "ANT current on the BMS page. If it is positive while charging, choose ANT as is.",
		  SettingType::choice, 0, 1, 1, DEFAULT_ANT_CURRENT_POSITIVE_IS_CHARGE, 0, "", SIGNS, SF_CONFIRM },
		{ "powerFromBms", "Power reading",
		  "Some BMS firmware reports power as a value. On: use the reading. Off: work it out as "
		  "volts x amps. Leave on, but if the power shows 0, try off.",
		  SettingType::onOff, 0, 1, 1, DEFAULT_POWER_FROM_BMS, 0, "", nullptr, 0 },

		// ---- BMS link ------------------------------------------------------------------------
		{ "bmsRequests", "Ask the BMS",
		  "Ask the BMS for its status. Only has an effect when the ESP32's TX is wired to the BMS's RX "
		  "(no ANT display). With a display connected, the display does the asking and we just listen.",
		  SettingType::onOff, 0, 1, 1, DEFAULT_BMS_SEND_REQUESTS, 0, "", nullptr, 0 },
		{ "bmsRequestMs", "Ask every",
		  "How often to ask the BMS for its status, when asking is on.",
		  SettingType::number, 200, 10000, 100, DEFAULT_BMS_REQUEST_MS, 0, "ms", nullptr, 0 },
		{ "bmsStaleMs", "Stale after",
		  "If no valid BMS frame has arrived for this long, stop sending CAN so the inverter fails "
		  "safe (its own 'lost the BMS' handling) rather than acting on stale numbers.",
		  SettingType::number, 2000, 60000, 1000, DEFAULT_BMS_STALE_MS, 0, "ms", nullptr, SF_CONFIRM },
		{ "bmsGapMs", "Frame gap",
		  "A BMS frame takes about 73ms to arrive at 19200 baud. If the line goes quiet for this "
		  "long part way through a frame, the partial frame is thrown away.",
		  SettingType::number, 10, 500, 5, DEFAULT_BMS_FRAME_GAP_MS, 0, "ms", nullptr, 0 },
		{ "runPin", "Enable pin",
		  "On: only talk to the BMS and send CAN while GPIO13 is held at 3.3V (the old shorting pin). "
		  "It is pulled down inside, so a disconnected pin means stopped. Off: always run.",
		  SettingType::onOff, 0, 1, 1, DEFAULT_RUN_ENABLE_PIN, 0, "", nullptr, SF_CONFIRM },

		// ---- CAN -----------------------------------------------------------------------------
		{ "canSendMs", "Send every",
		  "How often to send the full set of CAN messages to the inverter. The Pylontech protocol "
		  "specifies 1 second. At most 2 seconds: the ME3000SP restarts its CAN after 5 missed checks.",
		  SettingType::number, 200, 2000, 100, DEFAULT_CAN_SEND_MS, 0, "ms", nullptr, 0 },
		{ "canAttempts", "Attempts",
		  "How many times to try each CAN frame before giving up on it for this cycle. A failed "
		  "frame doesn't stop the others being sent.",
		  SettingType::number, 1, 10, 1, DEFAULT_CAN_SEND_ATTEMPTS, 0, "", nullptr, 0 },
		{ "canOneShot", "One-shot",
		  "On: the MCP2515 tries each frame exactly once (no automatic hardware retransmission); "
		  "failures are spotted and retried by Attempts. AntBmsToCan has always used one-shot.",
		  SettingType::onOff, 0, 1, 1, DEFAULT_CAN_ONE_SHOT, 0, "", nullptr, 0 },
		{ "canHealthMs", "Health check",
		  "How often to check the MCP2515 is still configured correctly (it could be reset by a "
		  "power glitch) and re-initialise it if not. Also logs its error counters.",
		  SettingType::number, 1000, 60000, 1000, DEFAULT_CAN_HEALTH_MS, 0, "ms", nullptr, 0 },
		{ "watchdogS", "Watchdog",
		  "If the battery task (BMS and CAN) stalls for this long, the ESP32 restarts itself. "
		  "Takes effect after a restart.",
		  SettingType::number, 5, 60, 1, DEFAULT_WATCHDOG_SECONDS, 0, "s", nullptr, SF_RESTART },

		// ---- Device --------------------------------------------------------------------------
		{ "screenOffS", "Screen off",
		  "Turn the screen off after this long without a key press (0 = never). CAN traffic never "
		  "keeps it on. The first key press only wakes it.",
		  SettingType::number, 0, 3600, 10, DEFAULT_SCREEN_TIMEOUT_SECONDS, 0, "s", nullptr, 0 },
		{ "modbusWrites", "Modbus writes",
		  "Let Modbus TCP clients (e.g. Home Assistant) change settings. Reading is always allowed. "
		  "Off makes Modbus read-only.",
		  SettingType::onOff, 0, 1, 1, DEFAULT_MODBUS_WRITES, 0, "", nullptr, 0 },
		{ "logLevel", "Log level",
		  "How much to write to the USB serial port and the network log (nc <name>.local 23). "
		  "Errors: problems only. Info: plus one line per CAN cycle. Debug: every BMS frame and every "
		  "CAN frame sent and received - useful when setting up, too chatty to leave on.",
		  SettingType::choice, 0, 3, 1, DEFAULT_LOG_LEVEL, 0, "", LOG_LEVELS, 0 },

		// ---- Debugging (never remembered) ------------------------------------------------------
		{ "testBattery", "Test battery",
		  "Pretend to be an ANT BMS: a complete frame built from the Test values below (cell count "
		  "from the Cells setting) is fed through the normal checks once a second, and real BMS "
		  "frames are ignored. For bench testing an inverter with no battery. The screen shows T. "
		  "Always off after a restart.",
		  SettingType::onOff, 0, 1, 1, 0, 0, "", nullptr, SF_VOLATILE | SF_CONFIRM },
		{ "testSoc", "Test SOC",
		  "Test battery: state of charge.",
		  SettingType::number, 0, 100, 1, 99, 0, "%", nullptr, SF_VOLATILE },
		{ "testCurrentDa", "Test current",
		  "Test battery: current, positive = charging (as the inverter will see it).",
		  SettingType::number, -2000, 2000, 1, -43, 1, "A", nullptr, SF_VOLATILE },
		{ "testCellMv", "Test cell V",
		  "Test battery: average cell voltage. The pack voltage follows from it and the cell count.",
		  SettingType::number, 1000, 4500, 1, 2545, 0, "mV", nullptr, SF_VOLATILE },
		{ "testSpreadMv", "Test spread",
		  "Test battery: highest cell minus lowest cell.",
		  SettingType::number, 0, 1000, 1, 73, 0, "mV", nullptr, SF_VOLATILE },
		{ "testTempC", "Test temp",
		  "Test battery: cell temperature. The MOSFET reads 3C warmer and the balancer 2C.",
		  SettingType::number, -30, 90, 1, 17, 0, "C", nullptr, SF_VOLATILE },
		{ "testChgMos", "Test chg MOS",
		  "Test battery: charge MOSFET on or off.",
		  SettingType::onOff, 0, 1, 1, 1, 0, "", nullptr, SF_VOLATILE },
		{ "testDisMos", "Test dis MOS",
		  "Test battery: discharge MOSFET on or off.",
		  SettingType::onOff, 0, 1, 1, 1, 0, "", nullptr, SF_VOLATILE },
		{ "pauseCan", "Pause CAN",
		  "Stop sending CAN to the inverter, as if the BMS had gone quiet, to see how the inverter "
		  "copes. Frames from the inverter are still received. Always off after a restart.",
		  SettingType::onOff, 0, 1, 1, 0, 0, "", nullptr, SF_VOLATILE | SF_CONFIRM },
		{ "s5Status", "S5 status frm",
		  "SMILE5 experiment, keep off: also send 0x185717F3. Byte 0 feeds the SMILE5's \"CloseMOS\" "
		  "recovery - its 0x0CF200C0 AA / 55 frames ask a sleeping AlphaESS battery to switch its "
		  "MOSFETs on, which an ANT BMS can't do. It is not a start-up gate, and it can't fire anyway "
		  "while the alarm frame 0x18F214F3 is all zero, as AntBmsToCan sends it.",
		  SettingType::onOff, 0, 1, 1, 0, 0, "", nullptr, SF_VOLATILE },
		{ "s5StatusValue", "S5 status val",
		  "SMILE5 experiment: the value of byte 0 in 0x185717F3.",
		  SettingType::number, 0, 255, 1, 0, 0, "", nullptr, SF_VOLATILE },

		// ---- Added later: CAN ------------------------------------------------------------------
		{ "canController", "Controller",
		  "Which CAN controller is fitted. MCP2515: the SPI module (MCP2515 + TJA1050), what AntBmsToCan "
		  "has always used. ESP32 TWAI: the CAN controller inside the ESP32, with a transceiver board "
		  "(SN65HVD230 at 3.3V, TJA1051, TJA1057...) on GPIO4 (TX) and GPIO33 (RX). Auto: at each start, "
		  "MCP2515 if one answers, otherwise ESP32 TWAI; the CAN page shows which. Takes effect after a "
		  "restart, so the two are never on the bus together.",
		  SettingType::choice, 0, 2, 1, DEFAULT_CAN_CONTROLLER, 0, "", CONTROLLERS, SF_CONFIRM | SF_RESTART },

		// ---- Added later: Debugging --------------------------------------------------------------
		{ "listenOnly", "Listen only",
		  "Receive only: send nothing and acknowledge nothing, so the box can sit on another system's CAN "
		  "bus (e.g. a real AlphaESS battery and inverter) without disturbing it, and log every frame on "
		  "CAN received. Pick the bus's speed with the Inverter setting. Use without the termination "
		  "jumper. Always off after a restart.",
		  SettingType::onOff, 0, 1, 1, 0, 0, "", nullptr, SF_VOLATILE | SF_CONFIRM },
	};
	// clang-format on

	volatile int32_t values[SETTING_COUNT];
	volatile uint32_t changes = 0;		// Only written from the main loop
	Settings strings;
	Preferences prefs;
	const char* NAMESPACE = "abtc";

	void applySideEffects(Setting s)
	{
		if (s == S_LOG_LEVEL)
		{
			logcfg::level = static_cast<uint8_t>(values[S_LOG_LEVEL]);
		}
	}

	int32_t pow10(uint8_t decimals)
	{
		int32_t p = 1;
		while (decimals--) p *= 10;
		return p;
	}
}

namespace settings
{
	void begin()
	{
		prefs.begin(NAMESPACE, false);
		for (uint8_t i = 0; i < SETTING_COUNT; i++)
		{
			const SettingInfo& in = TABLE[i];
			int32_t v = in.def;
			if (!(in.flags & SF_VOLATILE) && prefs.isKey(in.key))
			{
				v = prefs.getInt(in.key, in.def);
				if (!valid(static_cast<Setting>(i), v))
				{
					LOGE("Settings: %s = %ld in flash is out of range - using the default", in.key, static_cast<long>(v));
					v = in.def;
				}
			}
			values[i] = v;
			applySideEffects(static_cast<Setting>(i));
		}

		strlcpy(strings.deviceName, DEVICE_NAME, sizeof(strings.deviceName));
		strings.wifiSsid[0] = '\0';
		strings.wifiPassword[0] = '\0';
		if (prefs.isKey("name")) prefs.getString("name", strings.deviceName, sizeof(strings.deviceName));
		if (prefs.isKey("ssid")) prefs.getString("ssid", strings.wifiSsid, sizeof(strings.wifiSsid));
		if (prefs.isKey("wpass")) prefs.getString("wpass", strings.wifiPassword, sizeof(strings.wifiPassword));
		if (!validDeviceName(strings.deviceName)) strlcpy(strings.deviceName, DEVICE_NAME, sizeof(strings.deviceName));

		char a[24], b[24], c[24], d[24], e[24];
		format(S_INVERTER, values[S_INVERTER], a, sizeof(a));
		format(S_CVL, values[S_CVL], b, sizeof(b));
		format(S_DVL, values[S_DVL], c, sizeof(c));
		format(S_CCL, values[S_CCL], d, sizeof(d));
		format(S_DCL, values[S_DCL], e, sizeof(e));
		LOGF("Settings: inverter %s, %ld cells, CVL %s/cell, DVL %s/cell, CCL %s, DCL %s", a,
			 static_cast<long>(values[S_CELLS]), b, c, d, e);
		LOGF("Device name %s, WiFi %s", strings.deviceName, strings.wifiSsid[0] ? strings.wifiSsid : "(built-in network)");
	}

	const SettingInfo& info(Setting s) { return TABLE[s < SETTING_COUNT ? s : 0]; }

	int32_t value(Setting s) { return s < SETTING_COUNT ? values[s] : 0; }

	int find(const char* key)
	{
		for (uint8_t i = 0; i < SETTING_COUNT; i++)
		{
			if (strcmp(TABLE[i].key, key) == 0) return i;
		}
		return -1;
	}

	bool valid(Setting s, int32_t v)
	{
		if (s >= SETTING_COUNT) return false;
		return v >= TABLE[s].min && v <= TABLE[s].max;
	}

	bool set(Setting s, int32_t v, const char* source)
	{
		if (!valid(s, v)) return false;
		if (values[s] == v) return true;
		char before[24], after[24];
		format(s, values[s], before, sizeof(before));
		format(s, v, after, sizeof(after));
		values[s] = v;
		changes = changes + 1;
		const SettingInfo& in = TABLE[s];
		if (!(in.flags & SF_VOLATILE))
		{
			if (v == in.def) prefs.remove(in.key);		// Back to default: follow config.h from now on
			else prefs.putInt(in.key, v);
		}
		applySideEffects(s);
		LOGF("Setting %s: %s -> %s (%s)%s", in.key, before, after, source,
			 in.flags & SF_RESTART ? " - applies after a restart" : "");
		return true;
	}

	void reset(Setting s, const char* source)
	{
		if (s < SETTING_COUNT) set(s, TABLE[s].def, source);
	}

	void format(Setting s, int32_t v, char* out, size_t size)
	{
		const SettingInfo& in = info(s);
		switch (in.type)
		{
		case SettingType::onOff:
			snprintf(out, size, "%s", v ? "On" : "Off");
			return;
		case SettingType::choice:
			snprintf(out, size, "%s", (v >= in.min && v <= in.max) ? in.choices[v] : "?");
			return;
		case SettingType::number:
			break;
		}
		if (s == S_SCREEN_TIMEOUT && v == 0) { snprintf(out, size, "never"); return; }
		if (s == S_MODULES && v == 0) { snprintf(out, size, "auto"); return; }
		if (in.decimals == 0)
		{
			snprintf(out, size, "%ld%s", static_cast<long>(v), in.unit);
			return;
		}
		const int32_t p = pow10(in.decimals);
		const int32_t whole = v / p;
		const int32_t frac = (v < 0 ? -v : v) % p;
		snprintf(out, size, "%s%ld.%0*ld%s", (v < 0 && whole == 0) ? "-" : "", static_cast<long>(whole), in.decimals,
				 static_cast<long>(frac), in.unit);
	}

	void detail(Setting s, int32_t v, char* out, size_t size)
	{
		out[0] = '\0';
		const int32_t cells = values[S_CELLS];
		switch (s)
		{
		case S_CVL:
		case S_DVL:
			snprintf(out, size, "Pack %ld.%02ldV", static_cast<long>(v * cells / 1000), static_cast<long>((v * cells / 10) % 100));
			break;
		case S_CELLS:
			snprintf(out, size, "Pack %ld.%02ld-%ld.%02ldV", static_cast<long>(values[S_DVL] * v / 1000),
					 static_cast<long>((values[S_DVL] * v / 10) % 100), static_cast<long>(values[S_CVL] * v / 1000),
					 static_cast<long>((values[S_CVL] * v / 10) % 100));
			break;
		case S_INVERTER:
			snprintf(out, size, "%s", v == 0 ? "11-bit, 500 kbit/s" : v == 1 ? "29-bit, 250 kbit/s" : "29-bit, 500 kbit/s");
			break;
		case S_TYPE_CODE:
			snprintf(out, size, "Charge limit %s", (v == 3 || v == 13) ? "54.0V" : "57.6V");
			break;
		case S_TEST_CELL_MV:
			snprintf(out, size, "Pack %ld.%02ldV", static_cast<long>(v * cells / 1000), static_cast<long>((v * cells / 10) % 100));
			break;
		default:
			break;
		}
	}

	uint32_t version() { return changes; }

	bool debugActive() { return values[S_TEST_BATTERY] || values[S_PAUSE_CAN] || values[S_LISTEN_ONLY]; }

	const char* group(Setting s)
	{
		if (s == S_CAN_CONTROLLER) return "CAN";
		if (s == S_LISTEN_ONLY) return "Debugging";
		if (s <= S_EXTRA_FRAMES) return "Inverter";
		if (s <= S_POWER_FROM_BMS) return "Battery";
		if (s <= S_RUN_PIN) return "BMS link";
		if (s <= S_WATCHDOG_S) return "CAN";
		if (s <= S_MODBUS_WRITES) return "Device";
		return "Debugging";
	}

	Settings& get() { return strings; }

	void save()
	{
		prefs.putString("name", strings.deviceName);
		prefs.putString("ssid", strings.wifiSsid);
		prefs.putString("wpass", strings.wifiPassword);
		changes = changes + 1;
		LOGF("Settings: WiFi / device name saved");
	}

	bool validDeviceName(const char* name)
	{
		// A hostname: letters, digits and '-', not starting or ending with '-', 1-31 characters.
		const size_t n = strlen(name);
		if (n == 0 || n >= sizeof(Settings::deviceName) || name[0] == '-' || name[n - 1] == '-') return false;
		for (size_t i = 0; i < n; i++)
		{
			const char c = name[i];
			if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-')) return false;
		}
		return true;
	}
}
