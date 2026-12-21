// Host shim of Arduino's IPAddress (only what the panel uses).
#pragma once
#include <Arduino.h>
class IPAddress
{
public:
	IPAddress() {}
	IPAddress(uint8_t a, uint8_t b, uint8_t c, uint8_t d) : _b{ a, b, c, d } {}
	operator uint32_t() const { return _b[0] | (_b[1] << 8) | (_b[2] << 16) | (static_cast<uint32_t>(_b[3]) << 24); }
	String toString() const
	{
		char s[16];
		snprintf(s, sizeof(s), "%u.%u.%u.%u", _b[0], _b[1], _b[2], _b[3]);
		return String(s);
	}
private:
	uint8_t _b[4] = {};
};
