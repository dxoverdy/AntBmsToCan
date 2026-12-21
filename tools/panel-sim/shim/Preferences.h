// Host shim of ESP32 Preferences (NVS): an in-memory map, so the real Settings.cpp runs unchanged.
#pragma once
#include <Arduino.h>
#include <map>
#include <string>
#include <cstring>

class Preferences
{
public:
	bool begin(const char*, bool = false) { return true; }
	void end() {}
	uint16_t getUShort(const char* k, uint16_t d = 0) { return static_cast<uint16_t>(get(k, d)); }
	uint8_t getUChar(const char* k, uint8_t d = 0) { return static_cast<uint8_t>(get(k, d)); }
	bool getBool(const char* k, bool d = false) { return get(k, d) != 0; }
	int32_t getInt(const char* k, int32_t d = 0) { return static_cast<int32_t>(get(k, d)); }
	uint32_t getUInt(const char* k, uint32_t d = 0) { return static_cast<uint32_t>(get(k, d)); }
	bool isKey(const char* k) { return _v.count(k) || _s.count(k); }
	size_t getString(const char* k, char* out, size_t size)
	{
		auto it = _s.find(k);
		if (it == _s.end() || size == 0) return 0;
		strncpy(out, it->second.c_str(), size - 1);
		out[size - 1] = '\0';
		return strlen(out);
	}
	size_t putString(const char* k, const char* v) { _s[k] = v; return strlen(v); }
	size_t putUShort(const char* k, uint16_t v) { _v[k] = v; return 2; }
	size_t putUChar(const char* k, uint8_t v) { _v[k] = v; return 1; }
	size_t putBool(const char* k, bool v) { _v[k] = v; return 1; }
	size_t putInt(const char* k, int32_t v) { _v[k] = v; return 4; }
	size_t putUInt(const char* k, uint32_t v) { _v[k] = v; return 4; }
	bool remove(const char* k) { return _v.erase(k) + _s.erase(k) > 0; }
private:
	long get(const char* k, long d) { auto it = _v.find(k); return it == _v.end() ? d : it->second; }
	std::map<std::string, long> _v;
	std::map<std::string, std::string> _s;
};
