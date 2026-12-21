/*
Buttons.h - front panel keys.

Keys are sampled every 10ms by an esp_timer callback, independent of the main loop, so a press
is never lost while the loop is busy waiting on the inverter.  Debounced events are queued.
Direction keys auto-repeat when held, faster the longer they are held.
*/
#pragma once

#include <Arduino.h>

enum class Key : uint8_t { up, down, left, right, mid, set, back };

struct KeyEvent
{
	Key key;
	bool repeat;		// false for the initial press, true for auto-repeats
	uint32_t heldMs;	// how long the key has been held (for acceleration)
};

namespace buttons
{
	void begin();
	bool next(KeyEvent& event);		// Pops the next event, false if none
	void inject(Key key);			// A press from elsewhere (the web panel) - behaves like the real key
	const char* name(Key key);
}
