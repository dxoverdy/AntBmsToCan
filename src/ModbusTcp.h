/*
ModbusTcp.h - Modbus TCP server on port 502, for Home Assistant, Node-RED and similar.

Everything AntBmsToCan knows, as registers (full map: docs/modbus.md):
	Input registers (function 04)    live: every BMS reading, all cells, temperatures, MOSFET
	                                 status, what the inverter is being told, CAN and BMS counters,
	                                 the frames of the last CAN cycle and every frame ID received
	Holding registers (03, 06, 16)   every setting, by its position in the settings table
	                                 (src/Settings.h); writes need the "Modbus writes" setting on,
	                                 and are checked against the same ranges as the panel

Answers come straight from memory, so a request never waits on the BMS or the CAN bus, and the
server only runs in the main loop: it can't hold up the battery task.  Any unit id is accepted.
*/
#pragma once

#include <stdint.h>

namespace modbustcp
{
	// Input register blocks
	constexpr uint16_t IR_BMS = 0;
	constexpr uint16_t IR_CELLS = 30;			// 32 cells, mV
	constexpr uint16_t IR_CAN = 100;
	constexpr uint16_t IR_SYSTEM = 200;
	constexpr uint16_t IR_TX_FRAMES = 300;		// 8 frames x 8 registers
	constexpr uint16_t IR_RX_COUNT = 399;
	constexpr uint16_t IR_RX_FRAMES = 400;		// 24 IDs x 10 registers
	constexpr uint16_t IR_END = 640;

	// Holding registers beyond the settings
	constexpr uint16_t HR_RESET_COUNTERS = 100;	// Write 1

	void begin();
	void loop();
	uint8_t clientCount();
}
