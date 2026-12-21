/*
Log.h - diagnostics, to the USB serial port (115200 baud) and the network log (nc <name>.local 23).

The level is a setting (Menu -> Debugging -> Log level), so it can be turned up remotely without a
rebuild:
	LOGE  errors                      shown at level 1 and up
	LOGF  system events (WiFi, OTA...) shown at level 1 and up
	LOGI  one line per CAN cycle etc. shown at level 2 and up (the default)
	LOGD  every BMS and CAN frame     shown at level 3

logPrintf formats into its own buffer, so a long message can't overflow anything.  Safe from any task.
*/
#pragma once

#include <Arduino.h>
#include "config.h"
#include "NetLog.h"		// logPrintf: serial + network log

namespace logcfg
{
	constexpr uint8_t NONE = 0;
	constexpr uint8_t ERRORS = 1;
	constexpr uint8_t INFO = 2;
	constexpr uint8_t DEBUG = 3;
	extern volatile uint8_t level;		// Set from the "Log level" setting
}

#define LOG_AT(lvl, fmt, ...) do { if (logcfg::level >= (lvl)) logPrintf(fmt "\r\n", ##__VA_ARGS__); } while (0)
#define LOGE(fmt, ...) LOG_AT(logcfg::ERRORS, fmt, ##__VA_ARGS__)
#define LOGF(fmt, ...) LOG_AT(logcfg::ERRORS, fmt, ##__VA_ARGS__)
#define LOGI(fmt, ...) LOG_AT(logcfg::INFO, fmt, ##__VA_ARGS__)
#define LOGD(fmt, ...) LOG_AT(logcfg::DEBUG, fmt, ##__VA_ARGS__)
