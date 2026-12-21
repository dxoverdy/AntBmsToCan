/*
Name:		AntBmsToCan
Created:	11/Oct/2023
Author:		Daniel Young

This file is part of AntBmsToCan which is released under GNU GENERAL PUBLIC LICENSE.
See file LICENSE or go to https://choosealicense.com/licenses/gpl-3.0/ for full license details.

Listens to an ANT BMS and speaks battery CAN to the inverter: a SOFAR ME3000SP (Pylontech or its own
"General Lithium" protocol) or an AlphaESS SMILE5.  Adds a front panel (OLED + keypad), a web
panel and JSON API, a network log and Modbus TCP, none of which can hold up the battery side.

Settings: every one can be changed on the panel, the web panel or Modbus TCP; the defaults, with
their explanations, are in include/config.h.  Credentials: include/secrets.h.  Pins: include/pins.h.

Module map:
	Battery		the battery task: ANT BMS in (AntBms), CAN out (PylonCan / LithiumCan), MCP2515
	Settings	every setting, described once, kept in flash
	Ui			front panel (Buttons, Display)
	Net			WiFi and OTA updates (shared with AlphaRTU2TCP)
	NetLog		the log, over USB serial and the network (port 23)
	WebPanel	web panel and JSON API (port 80)
	ModbusTcp	Modbus TCP (port 502)
	TestBattery	a pretend ANT BMS for bench testing

How it works
- Every byte the ANT BMS sends is fed into a non-blocking frame parser.  Each valid frame (header,
  checksum and cell count all correct) replaces the latest known battery status.
- Independently, once a second, the latest status is encoded for the chosen inverter and sent.
- If no valid frame has been received for "Stale after", CAN sending stops so the inverter falls
  back to its own fault handling rather than acting on stale data.
- All of that runs in its own task at a higher priority than everything else (src/Battery.h).

With thanks to the following whose heavy lifting both inspired this particular development:
Sebastian Muszynski - https://github.com/syssi/esphome-ant-bms
JuWorkshop - https://github.com/JuWorkshop/AntBms-to-Ve.Can-Victron-Venus
SetFireLabs - https://www.setfirelabs.com/green-energy/pylontech-can-reading-can-replication
*/

#include <Arduino.h>
#include <esp_system.h>
#include <Preferences.h>
#include <WiFi.h>

#include "config.h"
#include "Battery.h"
#include "Buttons.h"
#include "CanBus.h"
#include "Display.h"
#include "Log.h"
#include "ModbusTcp.h"
#include "NetLog.h"
#include "Net.h"
#include "Settings.h"
#include "Timing.h"
#include "Ui.h"
#include "WebPanel.h"

namespace
{
	// Survive a crash-reboot (but not a power cycle) so repeated crashes can be detected.
	RTC_NOINIT_ATTR uint32_t crashMagic;
	RTC_NOINIT_ATTR uint8_t crashCount;
	constexpr uint32_t CRASH_MAGIC = 0xAB7C0DE5;

	bool safeMode = false;
	bool bootMarkedGood = false;
	constexpr uint32_t UPTIME_LOG_INTERVAL_MS = 15UL * 60 * 1000;
	uint64_t lastUptimeLog = 0;

	// Count starts by cause in flash, so the log (which a restart wipes) still shows what happened.
	// "power on" = supply lost (or a glitch on EN, or a dip too fast for the brownout detector).
	uint32_t starts = 0, powerLosses = 0, brownouts = 0, crashes = 0;
}

// Start counts for the panel, web and Modbus (counted in countBoot below).
namespace diag
{
	uint32_t starts() { return ::starts; }
	uint32_t powerLosses() { return ::powerLosses; }
	uint32_t brownouts() { return ::brownouts; }
	uint32_t crashes() { return ::crashes; }
}

namespace
{
	bool crashed(esp_reset_reason_t reason)
	{
		return reason == ESP_RST_PANIC || reason == ESP_RST_INT_WDT || reason == ESP_RST_TASK_WDT || reason == ESP_RST_WDT;
	}

	void countBoot(esp_reset_reason_t reason)
	{
		Preferences p;
		p.begin("boots", false);
		starts = p.getUInt("total", 0) + 1;
		powerLosses = p.getUInt("poweron", 0) + (reason == ESP_RST_POWERON ? 1 : 0);
		brownouts = p.getUInt("brownout", 0) + (reason == ESP_RST_BROWNOUT ? 1 : 0);
		crashes = p.getUInt("crash", 0) + (crashed(reason) ? 1 : 0);
		p.putUInt("total", starts);
		p.putUInt("poweron", powerLosses);
		p.putUInt("brownout", brownouts);
		p.putUInt("crash", crashes);
		p.end();
		LOGF("Start #%lu since first flash: %lu power loss, %lu brownout, %lu crash/watchdog", static_cast<unsigned long>(starts),
			 static_cast<unsigned long>(powerLosses), static_cast<unsigned long>(brownouts), static_cast<unsigned long>(crashes));
	}

	const char* resetReasonName(esp_reset_reason_t reason)
	{
		switch (reason)
		{
		case ESP_RST_POWERON: return "power on";
		case ESP_RST_SW: return "software restart";
		case ESP_RST_PANIC: return "crash (panic)";
		case ESP_RST_INT_WDT: return "interrupt watchdog";
		case ESP_RST_TASK_WDT: return "task watchdog";
		case ESP_RST_WDT: return "watchdog";
		case ESP_RST_BROWNOUT: return "brownout";
		default: return "other";
		}
	}

	// Repeated crashes soon after boot: come up with WiFi + OTA only, so a fixed build can be sent.
	void evaluateSafeMode(esp_reset_reason_t reason)
	{
		if (crashMagic != CRASH_MAGIC || !crashed(reason))
		{
			crashMagic = CRASH_MAGIC;
			crashCount = 0;
		}
		else if (crashCount < UINT8_MAX)
		{
			crashCount++;
		}
		safeMode = SAFE_MODE_CRASH_THRESHOLD > 0 && crashCount >= SAFE_MODE_CRASH_THRESHOLD;
	}

	void housekeeping()
	{
		const uint64_t uptime = uptimeMs();
		if (uptime - lastUptimeLog >= UPTIME_LOG_INTERVAL_MS)
		{
			lastUptimeLog = uptime;
			const uint32_t minutes = static_cast<uint32_t>(uptime / 60000);
			const battery::Snapshot s = battery::snapshot();
			LOGF("Up %luh%02lum, free heap %lu, WiFi RSSI %d; starts %lu (power loss %lu, brownout %lu, crash %lu); "
				 "CAN cycles ok %lu failed %lu, BMS frames %lu, task max pass %lums",
				 static_cast<unsigned long>(minutes / 60), static_cast<unsigned long>(minutes % 60),
				 static_cast<unsigned long>(ESP.getFreeHeap()), WiFi.RSSI(), static_cast<unsigned long>(starts),
				 static_cast<unsigned long>(powerLosses), static_cast<unsigned long>(brownouts), static_cast<unsigned long>(crashes),
				 static_cast<unsigned long>(s.counters.canCyclesOk), static_cast<unsigned long>(s.counters.canCyclesFailed),
				 static_cast<unsigned long>(s.counters.bmsValidFrames), static_cast<unsigned long>(s.taskLoopMaxMs));
		}
		if (!bootMarkedGood && uptime >= SAFE_MODE_STABLE_SECONDS * 1000ULL)
		{
			bootMarkedGood = true;
			crashCount = 0;
		}
		if (FORCE_RESTART_HOURS > 0 && uptime >= FORCE_RESTART_HOURS * 3600000ULL)
		{
			LOGF("Scheduled restart after %lu hours", static_cast<unsigned long>(FORCE_RESTART_HOURS));
			delay(100);
			ESP.restart();
		}
	}
}

void setup()
{
	// First: free the CAN bus.  A transceiver board on the TWAI pins would otherwise hold it dominant
	// (GPIO4 starts pulled low) until CAN starts - or forever in safe mode.  See CanBus.h.
	canbus::holdTwaiTxRecessive();

	// A transmit buffer means logging (from either task) doesn't wait for the USB serial port.
	Serial.setTxBufferSize(2048);
	Serial.begin(115200);
	const esp_reset_reason_t reason = esp_reset_reason();
	evaluateSafeMode(reason);
	LOGF("");
	LOGF("%s %s - reset reason: %s", PRODUCT_NAME, FW_VERSION, resetReasonName(reason));
	countBoot(reason);

	settings::begin();

	// The battery side first: CAN is running before WiFi has even started, and never waits for it.
	battery::begin(safeMode);

	display::begin();
	buttons::begin();
	ui::begin(safeMode);
	net::begin();
	netlog::begin();

	if (safeMode)
	{
		LOGF("SAFE MODE after %u crashes: WiFi and OTA only - no BMS or CAN", crashCount);
		return;
	}
	// After WiFi: it creates the TCP/IP stack and event loop these plug into.
	webpanel::begin();
	modbustcp::begin();
}

void loop()
{
	battery::mainLoopAlive();
	net::loop();
	netlog::loop();
	if (!net::otaInProgress())
	{
		if (!safeMode)
		{
			webpanel::loop();
			modbustcp::loop();
		}
		ui::loop();
	}
	housekeeping();
	// Let the idle task run (feeds its watchdog and lets WiFi's housekeeping through)
	delay(1);
}
