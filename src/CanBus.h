/*
CanBus.h - the CAN controller, whichever one is fitted.  Used only by the battery task.

	MCP2515     the SPI module (MCP2515 + TJA1050, 8 MHz crystal) with the MCP_CAN library - what
	            AntBmsToCan has always used, proven since 2023 (the live ME3000SP box).
	ESP32 TWAI  the CAN controller built into the ESP32, with ESP-IDF's own driver (driver/twai.h,
	            part of the Arduino core - no extra library), and any transceiver: SN65HVD230 (the
	            3.3 V board the v3 build uses), TJA1051, TJA1057... on PIN_TWAI_TX / PIN_TWAI_RX.
	            See docs/can-hardware.md.

Chosen with the "Controller" setting (CAN menu), at start-up: changing it needs a restart, so the
two are never on the bus together.  "Auto" (the default) probes for an MCP2515 at start-up (detect()).  Everything above this file (the encoders, the send cycle,
counters, the panel, web and Modbus) is the same whichever is used.

Both send each frame once ("one shot") and check whether it got onto the bus and was acknowledged,
so the battery task can retry it; neither ever sends a stale frame late.  Both can listen only
(Debugging -> Listen only): no frames, no acknowledgements, so they can sit on another system's CAN
bus without disturbing it.
*/
#pragma once

#include <stdint.h>

#include "CanFrame.h"

namespace canbus
{
	enum class Controller : uint8_t { mcp2515 = 0, twai = 1 };
	constexpr uint8_t CONTROLLER_AUTO = 2;		// The setting's third choice: detect() decides

	/*
	Drives the TWAI TX pin high (recessive).  The ESP32 pulls GPIO4 low at reset, and the SN65HVD230's
	own pull-up is too weak to win (the pin ends up around 1 V, undefined), so until the TWAI driver takes
	the pin it could hold the whole bus dominant.  (A 10k pull-up on the board covers the time before
	setup() runs.)  Called first thing in setup() (and when the driver lets go of the pin),
	so the bus is free while the ESP32 starts, in safe mode, and with the MCP2515 in use.  Harmless when
	nothing is wired to GPIO4.
	*/
	void holdTwaiTxRecessive();

	// Auto: an MCP2515 if one answers on the SPI pins (reset, then registers read back), else TWAI.
	// Takes a few milliseconds (up to ~0.1 s with nothing there).  Call before begin().
	Controller detect();

	struct Config
	{
		Controller controller;
		uint16_t kbps;			// 250 or 500
		bool oneShot;			// MCP2515: hardware tries once.  TWAI: always one shot (see CanBus.cpp)
		bool listenOnly;
	};

	// (Re)starts the controller with this configuration.  false = it wouldn't start (logged).
	bool begin(const Config& config);

	// Sends one frame, up to 'attempts' times.  false = every attempt failed; *reason says why.
	bool send(const CanFrame& frame, uint8_t attempts, const char** reason);

	// The next received frame, if there is one.  Never waits.
	bool receive(CanFrame& frame, bool& remoteRequest);

	enum class Health : uint8_t { ok, restarted, failed };

	// Checks the controller is still set up and on the bus, putting it right if not (MCP2515 lost its
	// settings, TWAI went bus-off).  Returns its error counters; 'state' is the MCP2515's error flag
	// register (EFLG) or, for TWAI, 0 running / 1 stopped / 2 bus-off / 3 recovering.
	// TWAI only (does nothing for the MCP2515, which recovers by itself): bus-off -> start recovery,
	// stopped after recovery -> start.  Never waits.  Called after a cycle in which every frame failed.
	void recoverIfBusOff();

	Health check(uint8_t& txErrors, uint8_t& rxErrors, uint8_t& state);

	const Config& config();
	const char* name(Controller c);
}
