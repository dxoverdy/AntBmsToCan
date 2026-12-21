/*
NetLog.h - the serial log, also readable over the network.

Every LOGF line goes to the USB serial port as before and into a small history buffer.  A TCP
client on NETWORK_LOG_PORT (23) gets the history first - so start-up messages are visible after the
box has booted at the inverter - then every new line live:

	nc <device name>.local 23

Read-only: anything the client sends is ignored.  One client at a time; a new one replaces the old.
Runs in safe mode too.  Not covered: ESP-IDF's own "E (...)" lines and crash dumps, which only go
to the serial port (the reset reason after a crash is logged, so it shows in the history).
*/
#pragma once

#include <stdarg.h>

// printf-style: formats one log line (the caller supplies the line ending).
void logPrintf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

namespace netlog
{
	void begin();		// After WiFi has started (needs the TCP/IP stack)
	void loop();
}
