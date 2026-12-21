/*
Display.h - SH1106G 128x64 OLED driver: drawing surface, sleep/wake, OTA progress.

What is shown is decided by Ui.cpp.  The panel is switched off (not just blanked) while asleep,
which also protects it from burn-in.
*/
#pragma once

#include <Arduino.h>
#include <Adafruit_SH110X.h>

namespace display
{
	constexpr int16_t WIDTH = 128;
	constexpr int16_t HEIGHT = 64;
	constexpr uint8_t COLUMNS = 21;		// 6px font

	void begin();
	bool present();

	Adafruit_SH1106G& gfx();	// Draw into the buffer, then call show()
	void show();				// Push the buffer to the panel (ignored while asleep)

	void setAwake(bool awake);
	bool awake();

	// Full-screen OTA progress, drawn immediately and waking the panel.
	void showOta(const char* status, int percent);
}
