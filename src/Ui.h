/*
Ui.h - front panel: status pages, menu and editors on the OLED, driven by the navigation keys.

	Asleep    -> any key wakes (that press does nothing else)
	Status    LEFT/RIGHT page (Battery, Cells, BMS, CAN, Network, System)   SET or MID menu   BACK sleep
	Menu      UP/DOWN move      SET/MID/RIGHT select   BACK/LEFT back
	Setting   UP/DOWN scroll the explanation down to the value   SET/MID/RIGHT change   BACK/LEFT back
	Editor    UP/DOWN change (hold to speed up)   SET/MID accept   BACK cancel
	Confirm   SET/MID go        BACK no

The screen turns off after the "Screen off" setting with no key presses; CAN traffic never keeps it on.
Shared design with AlphaRTU2TCP's panel (same keys, same layout).
*/
#pragma once

#include <stdint.h>

namespace ui
{
	void begin(bool safeMode);
	void loop();
	uint32_t msSinceKey();		// Since the last key press (panel or web)
}
