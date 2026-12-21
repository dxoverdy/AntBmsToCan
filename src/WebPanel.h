/*
WebPanel.h - the front panel in a web browser, every setting, plus a JSON API.

http://<device name>.local/ (or the IP address) shows the live OLED screen with the seven buttons
(presses go through exactly the same code as the real keys, so it is the real menu), a live summary,
every setting with its explanation, WiFi set-up and firmware upload.  The same server answers:

	GET  /api/screen          the 128x64 screen buffer (1024 bytes, 8-row strips, one byte per column);
	                          header X-Awake: 1/0, X-Frame: a number that changes when the screen does
	POST /api/key?k=up        press a key: up down left right mid set back
	GET  /api/status          JSON: firmware, uptime, starts, WiFi, battery summary, CAN summary
	GET  /api/bms             JSON: everything in the latest BMS frame, every cell, status texts
	GET  /api/can             JSON: the frames of the last CAN cycle, and every ID received
	GET  /api/settings        JSON: every setting's value ({"cells":22,...}, raw units as in docs/modbus.md)
	GET  /api/settings?meta=1 JSON: the same with labels, explanations, ranges, units, choices
	POST /api/settings        change settings, form fields in raw units (cells=22&cclDa=400);
	                          all checked before any is changed.  reset=<key> puts one back to default.
	POST /api/counters/reset  zero the BMS and CAN counters
	POST /api/restart         restart AntBmsToCan
	GET  /api/wifi, /api/wifi/scan, POST /api/wifi/connect, /api/wifi/clear   (as AlphaRTU2TCP)
	POST /api/update          firmware upload (multipart, field "firmware")

Everything needs the login: user WEB_USER, password OTA_PASSWORD (or WEB_PASSWORD) from secrets.h.
Plain HTTP - fine on a home network, never expose it to the internet.  ENABLE_WEB_PANEL in config.h.
The screen view needs the OLED fitted (it mirrors the OLED's own memory); the API doesn't.
The web server runs in the main loop only, so a slow browser can't hold up the battery task.
*/
#pragma once

namespace webpanel
{
	void begin();		// After WiFi has started
	void loop();
}
