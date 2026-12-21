// Host shim of the few Arduino-core pieces the panel code uses.  Time is simulated (sim::nowMs).
#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <cstdlib>
#include <string>

namespace sim
{
	extern uint32_t nowMs;		// The simulated millis() clock
}

inline uint32_t millis() { return sim::nowMs; }
inline uint32_t micros() { return sim::nowMs * 1000u; }
inline void delay(uint32_t ms) { sim::nowMs += ms; }
inline void yield() {}

class String
{
public:
	String(const char* s = "") : _s(s ? s : "") {}
	String(const std::string& s) : _s(s) {}
	const char* c_str() const { return _s.c_str(); }
	size_t length() const { return _s.size(); }
private:
	std::string _s;
};

class SerialShim
{
public:
	void begin(unsigned long) {}
	int printf(const char* fmt, ...) __attribute__((format(printf, 2, 3)))
	{
		va_list a;
		va_start(a, fmt);
		const int n = vfprintf(stderr, fmt, a);
		va_end(a);
		return n;
	}
	size_t write(const uint8_t* b, size_t n) { return fwrite(b, 1, n, stderr); }
	size_t print(const char* s) { return fputs(s, stderr) >= 0 ? strlen(s) : 0; }
	size_t println(const char* s = "") { return print(s) + print("\n"); }
};
extern SerialShim Serial;

class EspShim
{
public:
	[[noreturn]] void restart() { fprintf(stderr, "sim: ESP.restart()\n"); exit(0); }
	uint32_t getFreeHeap() { return 182000; }
};
extern EspShim ESP;
