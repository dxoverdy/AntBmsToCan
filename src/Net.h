/*
Net.h - WiFi and over-the-air updates.

Nothing here blocks except scan(): each call to loop() advances the connection and returns, and OTA
is serviced in every state so a new build can always be sent.

Which network:
	- the one saved in flash (chosen on the panel or the web panel), else
	- the one built in from secrets.h.
	A new network is only saved once it has been joined: join() tries it for up to JOIN_TIMEOUT_MS
	and goes back to the network in use if it fails.  If the saved network is unreachable for a
	while, the built-in one is tried too (taking turns), so a box with a mistyped or stale network
	still comes back on the network it was built for.  forget() clears the saved network and name.
*/
#pragma once

#include <Arduino.h>
#include <WiFi.h>

namespace net
{
	constexpr size_t SSID_SIZE = 33;		// 32 characters
	constexpr size_t PASSWORD_SIZE = 65;	// 64 characters

	struct Network
	{
		char ssid[SSID_SIZE];
		int8_t rssi;
		bool open;			// No password
	};

	enum class Join : uint8_t { none, trying, joined, failed };

	void begin();
	void loop();
	void serviceOta();		// Safe to call from inside long-running work
	bool wifiConnected();
	bool otaInProgress();

	const char* hostname();		// The device name in use
	const char* ssid();			// The network in use (or being tried)
	const char* builtInSsid();	// From secrets.h
	bool onBuiltIn();			// Using the built-in network (nothing saved, or the saved one is unreachable)
	bool hasSaved();			// A network is saved in flash

	uint8_t scan(Network* out, uint8_t max);	// Blocks ~2-4s.  Strongest first, one entry per name.

	// Try a network (and device name).  password nullptr = keep the current password (same network).
	void join(const char* name, const char* ssid, const char* password);
	Join joinState();
	uint32_t joinSeconds();			// Since join() was called
	const char* joinSsid();			// The network being / last tried

	void forget();		// Clear the saved network and name (back to DEVICE_NAME on the built-in network)
}
