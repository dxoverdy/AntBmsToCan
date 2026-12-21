/*
Battery.h - the part that matters: ANT BMS in, CAN out.

Runs in its own FreeRTOS task ("battery"), at a higher priority than everything else on its core,
so nothing the panel, WiFi, web panel, Modbus TCP or an OTA update does can hold it up:

	- every byte the ANT BMS sends is fed into the frame parser (src/AntBms.h); each valid frame
	  (header, checksum and cell count all correct) replaces the latest known battery status;
	- once a second (setting "Send every") the latest status is encoded for the chosen inverter
	  (src/PylonCan.h or src/LithiumCan.h) and sent, each frame checked and retried;
	- if no valid frame has arrived for "Stale after", CAN sending stops so the inverter falls back
	  to its own fault handling rather than acting on stale data;
	- everything the inverter sends is received and kept (per ID) for the panel, web and Modbus;
	- the CAN controller (src/CanBus.h: MCP2515 or the ESP32's own) is checked every few seconds and
	  put right if it has lost its settings or gone bus-off;
	- the task watchdog restarts the ESP32 if this task ever stalls.

The rest of the firmware only reads copies (snapshot(), lastCycle(), received()).
*/
#pragma once

#include <stdint.h>

#include "AntBms.h"
#include "CanFrame.h"
#include "Settings.h"

namespace battery
{
	enum class TxState : uint8_t
	{
		starting,		// CAN controller not started yet
		canFault,		// CAN controller won't start (wiring?), retrying
		stopped,		// "Enable pin" setting on and GPIO13 low
		waiting,		// No valid BMS frame yet
		sending,
		stale,			// BMS data too old: nothing sent, so the inverter fails safe
		paused,			// Debugging -> Pause CAN
		listening,		// Debugging -> Listen only: receiving, sending nothing
		windingDown		// BMS data too old, 29-bit modes: a few cycles saying nothing is allowed, then stale
	};

	struct Counters
	{
		uint32_t bmsValidFrames;
		uint32_t bmsBadChecksum;
		uint32_t bmsBadCellCount;
		uint32_t bmsPartialFrames;
		uint32_t canCyclesOk;
		uint32_t canCyclesFailed;
		uint32_t canFramesSent;
		uint32_t canFramesFailed;
		uint32_t canCyclesSkippedStale;
		uint32_t canReinitialisations;
		uint32_t inverterFrames;			// Every frame received
	};

	struct Snapshot
	{
		// BMS
		bool haveStatus;
		AntBms::Status status;
		uint32_t statusAgeMs;
		bool testBattery;					// The status came from the test battery
		uint32_t bmsDiscardedBytes;
		uint8_t lastBadCellCount;			// What the last rejected frame claimed

		// CAN
		TxState tx;
		InverterMode inverter;
		uint16_t kbps;
		bool extendedIds;
		uint8_t controller;					// canbus::Controller in use: 0 MCP2515, 1 ESP32 TWAI (Auto has picked one)
		bool listenOnly;
		uint8_t lastSent;					// Frames that went out in the last cycle...
		uint8_t lastTotal;					// ...out of
		uint32_t lastCycleAgeMs;			// UINT32_MAX = no cycle yet
		uint32_t inverterAgeMs;				// Since the last frame received, UINT32_MAX = never
		uint8_t tec, rec, eflg;				// Error counters, and MCP2515 EFLG / TWAI state (at the last health check)

		// What the inverter is being told
		int16_t sentCurrentDeciAmps;		// + = charging
		int16_t sentTemperatureDeciC;		// Pylon modes; the 29-bit modes send lowest/highest
		bool chargeAllowed;					// 29-bit modes (Pylon: always, unless PYLON_SPEC flags say otherwise)
		bool dischargeAllowed;
		uint16_t chargeWatts;				// 29-bit modes
		uint16_t dischargeWatts;
		uint8_t modules;

		Counters counters;
		uint32_t taskLoopMaxMs;				// Longest single pass of the battery task (since counters reset)
	};

	struct FrameRecord
	{
		CanFrame frame;
		bool ok;
	};

	struct RxSummary
	{
		CanFrame frame;						// The latest with this ID
		uint32_t count;
		uint32_t ageMs;
	};

	void begin(bool safeMode);				// Starts the task (does nothing in safe mode)
	void mainLoopAlive();					// Called from loop(); see MAIN_LOOP_STALL_RESTART_SECONDS

	Snapshot snapshot();
	uint8_t lastCycle(FrameRecord* out, uint8_t max);	// The frames of the last send cycle, in order
	uint8_t received(RxSummary* out, uint8_t max);		// One per ID received, lowest ID first
	void resetCounters();

	// For the panel's activity arrows (cheap, no copying)
	uint32_t lastTxMs();
	uint32_t lastRxMs();

	const char* txStateName(TxState s);
	const char* inverterName(InverterMode m);
}
