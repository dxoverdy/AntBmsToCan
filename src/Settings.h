/*
Settings.h - every setting AntBmsToCan has, described once, in one table.

The front panel menu, the web panel / web API and Modbus TCP are all driven from the same table
(src/Settings.cpp), so they always agree on names, ranges, units and explanations.  Values are kept
in the ESP32's flash (NVS) and survive restarts and firmware updates; the defaults are in
include/config.h.  The Debugging settings are the exception: they are never remembered, so a test
battery or paused CAN can't survive a restart.

Threading: settings are changed only from the main loop (panel, web, Modbus).  The battery task
reads them with value(); a 32-bit read is atomic on the ESP32, so no lock is needed.

ORDER MATTERS: a setting's position in the Setting enum is its Modbus holding register address
(docs/modbus.md).  Only ever add new settings at the end, before SETTING_COUNT.
*/
#pragma once

#include <stddef.h>
#include <stdint.h>

enum Setting : uint8_t
{
	// Inverter
	S_INVERTER,				// 0
	S_CAN_PROFILE,			// 1
	S_FLAGS_FROM_BMS,		// 2
	S_TYPE_CODE,			// 3
	S_MODULES,				// 4
	S_ANNOUNCE,				// 5
	S_EXTRA_FRAMES,			// 6
	// Battery
	S_CELLS,				// 7
	S_CVL,					// 8
	S_DVL,					// 9
	S_CCL,					// 10
	S_DCL,					// 11
	S_SOH,					// 12
	S_CURRENT_SIGN,			// 13
	S_POWER_FROM_BMS,		// 14
	// BMS link
	S_BMS_REQUESTS,			// 15
	S_BMS_REQUEST_MS,		// 16
	S_BMS_STALE_MS,			// 17
	S_BMS_GAP_MS,			// 18
	S_RUN_PIN,				// 19
	// CAN
	S_CAN_SEND_MS,			// 20
	S_CAN_ATTEMPTS,			// 21
	S_CAN_ONE_SHOT,			// 22
	S_CAN_HEALTH_MS,		// 23
	S_WATCHDOG_S,			// 24
	// Device
	S_SCREEN_TIMEOUT,		// 25
	S_MODBUS_WRITES,		// 26
	S_LOG_LEVEL,			// 27
	// Debugging - never remembered across a restart
	S_TEST_BATTERY,			// 28
	S_TEST_SOC,				// 29
	S_TEST_CURRENT,			// 30
	S_TEST_CELL_MV,			// 31
	S_TEST_SPREAD_MV,		// 32
	S_TEST_TEMP,			// 33
	S_TEST_CHG_MOS,			// 34
	S_TEST_DIS_MOS,			// 35
	S_PAUSE_CAN,			// 36
	S_S5_STATUS_FRAME,		// 37
	S_S5_STATUS_VALUE,		// 38
	// Added later (kept at the end so the Modbus addresses above never move)
	S_CAN_CONTROLLER,		// 39 - CAN menu
	S_LISTEN_ONLY,			// 40 - Debugging menu, never remembered
	SETTING_COUNT
};

// Values of S_INVERTER
enum class InverterMode : uint8_t { me3000Pylon = 0, me3000GeneralLithium = 1, smile5 = 2 };

enum class SettingType : uint8_t { number, onOff, choice };

// SettingInfo::flags
constexpr uint8_t SF_CONFIRM = 0x01;	// The panel asks "are you sure" (it changes what the inverter is told)
constexpr uint8_t SF_VOLATILE = 0x02;	// Debugging: never saved, back to its default at every start
constexpr uint8_t SF_RESTART = 0x04;	// Takes effect after a restart

struct SettingInfo
{
	const char* key;			// Flash key and web API name (15 characters at most)
	const char* label;			// Menu label (13 characters at most, the value goes on the right)
	const char* help;			// The explanation shown on the OLED and the web panel
	SettingType type;
	int32_t min;
	int32_t max;
	int32_t step;				// For the panel's UP/DOWN
	int32_t def;				// Default, from config.h
	uint8_t decimals;			// Shown as value / 10^decimals (e.g. 400 with 1 -> 40.0)
	const char* unit;
	const char* const* choices;	// SettingType::choice
	uint8_t flags;
};

// WiFi and the device name, edited on the panel's WiFi menu and the web panel (src/Net.cpp)
struct Settings
{
	char deviceName[32];		// Hostname / mDNS name / OTA name
	char wifiSsid[33];			// Empty: the network built in from secrets.h
	char wifiPassword[65];
};

namespace settings
{
	void begin();

	// --- The table ---------------------------------------------------------------------------
	const SettingInfo& info(Setting s);
	int32_t value(Setting s);
	int find(const char* key);					// Setting index, or -1

	// Checks the range (and for choices the index), stores it, saves it unless volatile, and logs
	// who changed it ("panel", "web", "modbus").  false = out of range, nothing changed.
	bool set(Setting s, int32_t value, const char* source);
	bool valid(Setting s, int32_t value);
	void reset(Setting s, const char* source);	// Back to the default

	// "57.6V" style text for a value (unit, decimals, choice names, "never", "auto")
	void format(Setting s, int32_t value, char* out, size_t size);
	// An extra line explaining a value in context, e.g. CVL 2618 -> "Pack 57.59V".  Empty if none.
	void detail(Setting s, int32_t value, char* out, size_t size);

	// Increases whenever any setting changes (the battery task watches it)
	uint32_t version();

	bool debugActive();							// Test battery on, or CAN paused
	const char* group(Setting s);				// "Inverter", "Battery"... as on the panel's menu

	// --- WiFi / device name ------------------------------------------------------------------
	Settings& get();
	void save();								// Writes the WiFi / name strings
	bool validDeviceName(const char* name);		// Usable as a hostname
}
