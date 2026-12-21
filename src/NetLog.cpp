#include "NetLog.h"

#include <Arduino.h>
#include <WiFi.h>

#include "config.h"

namespace
{
	// History ring buffer.  Written from any task (LOGF is used from event handlers too), read by
	// netlog::loop() in the main loop.  'written' counts every byte ever added, so a reader can tell
	// how far behind it is and whether the ring has overtaken it.
	char history[NETWORK_LOG_HISTORY_BYTES];
	uint32_t written = 0;
	portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

	WiFiServer server(NETWORK_LOG_PORT);
	WiFiClient client;
	uint32_t sent = 0;			// 'written' position the client has been sent up to
	bool started = false;

	void append(const char* text, size_t length)
	{
		portENTER_CRITICAL(&lock);
		for (size_t i = 0; i < length; i++)
		{
			history[written % sizeof(history)] = text[i];
			written++;
		}
		portEXIT_CRITICAL(&lock);
	}

	// Copies up to 'max' bytes from position 'from' into 'out'.  Skips ahead if the ring has
	// already overwritten 'from'.  Returns the count; updates 'from'.
	size_t copyFrom(uint32_t& from, char* out, size_t max)
	{
		portENTER_CRITICAL(&lock);
		if (written - from > sizeof(history))
		{
			from = written - sizeof(history);
		}
		size_t n = 0;
		while (from + n < written && n < max)
		{
			out[n] = history[(from + n) % sizeof(history)];
			n++;
		}
		portEXIT_CRITICAL(&lock);
		from += n;
		return n;
	}
}

void logPrintf(const char* fmt, ...)
{
	char line[256];
	va_list args;
	va_start(args, fmt);
	int length = vsnprintf(line, sizeof(line), fmt, args);
	va_end(args);
	if (length < 0)
	{
		return;
	}
	if (static_cast<size_t>(length) >= sizeof(line))
	{
		// Too long: keep what fits and end the line properly.
		length = sizeof(line) - 1;
		line[length - 2] = '\r';
		line[length - 1] = '\n';
	}
	Serial.write(reinterpret_cast<const uint8_t*>(line), length);
	if (ENABLE_NETWORK_LOG)
	{
		append(line, length);
	}
}

namespace netlog
{
	void begin()
	{
		if (!ENABLE_NETWORK_LOG)
		{
			return;
		}
		server.begin();
		server.setNoDelay(true);
		started = true;
		logPrintf("Network log on port %u\r\n", NETWORK_LOG_PORT);
	}

	void loop()
	{
		if (!started)
		{
			return;
		}

		if (server.hasClient())
		{
			if (client.connected())
			{
				client.stop();		// Newest client wins
			}
			client = server.accept();
			client.setNoDelay(true);
			client.printf("%s %s - log history follows, then live lines\r\n", PRODUCT_NAME, FW_VERSION);
			sent = 0;				// Send everything still in the history
		}

		if (!client.connected())
		{
			return;
		}
		while (client.available())
		{
			client.read();			// Read-only log: ignore input
		}

		// Send what's new, a bounded amount per pass so the main loop keeps moving.
		char chunk[512];
		for (int pass = 0; pass < 4; pass++)
		{
			const size_t n = copyFrom(sent, chunk, sizeof(chunk));
			if (n == 0)
			{
				break;
			}
			if (client.write(reinterpret_cast<const uint8_t*>(chunk), n) != n)
			{
				client.stop();		// Client gone or stalled
				break;
			}
		}
	}
}
