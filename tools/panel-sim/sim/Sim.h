// Shared between the stubs and the tour driver.
#pragma once
#include <Arduino.h>
#include "Buttons.h"

namespace sim
{
	constexpr int16_t W = 128;
	constexpr int16_t H = 64;
	extern uint8_t shown[W * H];		// What the panel last showed (display() copies here)
	extern bool captureBusy;			// Driver: save the next screen shown mid-action ("please wait")
	void onShow();						// Called by display(); saves a frame if captureBusy

	void pushKey(Key key, bool repeat, uint32_t heldMs);
	time_t epochNow();
}
