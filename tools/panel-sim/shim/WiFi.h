// Host shim of the WiFi object: a connected station with a fixed address and signal.
#pragma once
#include <Arduino.h>
#include <IPAddress.h>

enum { WL_IDLE_STATUS = 0, WL_CONNECTED = 3, WL_DISCONNECTED = 6 };

class WiFiShim
{
public:
	int8_t RSSI() { return -61; }
	IPAddress localIP() { return IPAddress(192, 168, 1, 145); }
	int status() { return WL_CONNECTED; }
	String SSID() { return String("HomeNet"); }
};
extern WiFiShim WiFi;
