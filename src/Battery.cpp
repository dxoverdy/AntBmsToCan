/*
Battery.cpp - see Battery.h

The BMS handling and send cycle are the code AntBmsToCan has run since 2023 (tidied in 2026), moved
into its own task; the CAN controller itself is in CanBus.cpp.  In ME3000 Pylon mode the frames on the wire are byte-for-byte what they were.

This file is part of AntBmsToCan which is released under GNU GENERAL PUBLIC LICENSE.
See file LICENSE or go to https://choosealicense.com/licenses/gpl-3.0/ for full license details.
*/

#include "Battery.h"

#include <Arduino.h>
#include <esp_task_wdt.h>
#include <inttypes.h>
#include <string.h>

#include "config.h"
#include "pins.h"
#include "CanBus.h"
#include "LithiumCan.h"
#include "Log.h"
#include "PylonCan.h"
#include "TestBattery.h"

namespace
{
	constexpr uint32_t BMS_BAUD_RATE = 19200;
	constexpr uint32_t CAN_INIT_RETRY_MS = 2000;
	constexpr uint32_t TEST_FRAME_INTERVAL_MS = 1000;
	constexpr uint8_t RX_TABLE_SIZE = 24;

	HardwareSerial bmsSerial(BMS_UART_NUM);
	AntBms::FrameParser parser;
	TaskHandle_t taskHandle = nullptr;

	// ---- Shared with the rest of the firmware, under 'lock' ----------------------------------
	portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
	battery::Snapshot shared = {};
	uint32_t statusMillis = 0;				// When shared.status arrived
	uint32_t lastCycleMillis = 0;
	uint32_t lastInverterMillis = 0;
	battery::FrameRecord cycleFrames[PylonCan::FRAME_COUNT > LithiumCan::MAX_FRAMES ? PylonCan::FRAME_COUNT : LithiumCan::MAX_FRAMES];
	uint8_t cycleFrameCount = 0;
	struct RxEntry { CanFrame frame; uint32_t count; uint32_t lastMs; };
	RxEntry rxTable[RX_TABLE_SIZE];
	uint8_t rxCount = 0;
	volatile uint32_t lastTx = 0;
	volatile uint32_t lastRx = 0;
	volatile uint32_t mainLoopMillis = 0;

	// ---- Task-local -------------------------------------------------------------------------
	bool canReady = false;
	InverterMode activeMode = InverterMode::me3000Pylon;
	bool activeOneShot = true;
	bool activeListenOnly = false;
	canbus::Controller controller = canbus::Controller::mcp2515;	// Fixed at start-up
	uint32_t settingsVersion = UINT32_MAX;
	bool testWasOn = false;
	LithiumCan::Guard guard;
	uint8_t windDownLeft = 0;		// 29-bit modes: withdrawal cycles still to send once the BMS data is stale

	struct Lock
	{
		Lock() { portENTER_CRITICAL(&lock); }
		~Lock() { portEXIT_CRITICAL(&lock); }
	};

	bool checkTimer(uint32_t* lastRun, uint32_t interval)
	{
		// Unsigned subtraction gives the right answer across millis() wrapping (~49.7 days)
		const uint32_t now = millis();
		if ((uint32_t)(now - *lastRun) >= interval)
		{
			*lastRun = now;
			return true;
		}
		return false;
	}

	int32_t setting(Setting s) { return settings::value(s); }

	InverterMode modeSetting() { return static_cast<InverterMode>(setting(S_INVERTER)); }

	uint16_t kbpsFor(InverterMode m) { return m == InverterMode::me3000GeneralLithium ? 250 : 500; }

	bool operationEnabled()
	{
		return !setting(S_RUN_PIN) || digitalRead(PIN_RUN_ENABLE) == HIGH;
	}

	void setTx(battery::TxState s)
	{
		Lock l;
		shared.tx = s;
	}

	// =========================================================================================
	// CAN (the controller itself is in CanBus.cpp)
	// =========================================================================================
	/*
	(Re)starts the CAN controller for the chosen inverter: its bit rate, one shot as configured,
	listen-only if Debugging -> Listen only is on.
	*/
	bool canInit()
	{
		const InverterMode mode = modeSetting();
		const bool oneShot = setting(S_CAN_ONE_SHOT) != 0;
		const bool listenOnly = setting(S_LISTEN_ONLY) != 0;
		if (!canbus::begin({ controller, kbpsFor(mode), oneShot, listenOnly }))
		{
			return false;
		}

		activeMode = mode;
		activeOneShot = oneShot;
		activeListenOnly = listenOnly;
		guard = LithiumCan::Guard();
		windDownLeft = 0;			// A mode change while stale means silence straight away
		{
			Lock l;
			shared.inverter = mode;
			shared.kbps = kbpsFor(mode);
			shared.extendedIds = mode != InverterMode::me3000Pylon;
			shared.listenOnly = listenOnly;
		}
		LOGF("%s: initialised for %s, %u kbit/s, %s IDs%s", canbus::name(controller), battery::inverterName(mode), kbpsFor(mode),
			 mode == InverterMode::me3000Pylon ? "11-bit" : "29-bit", listenOnly ? ", listening only" : oneShot ? ", one shot" : "");
		return true;
	}

	/*
	Makes sure the controller is still set up correctly (an MCP2515 could have been reset by a power
	glitch; a TWAI controller could have gone bus-off), putting it right if not.  Also reports error
	counters and the inverter.
	*/
	void canHealthCheck()
	{
		uint8_t tec = 0, rec = 0, flags = 0;
		const canbus::Health health = canbus::check(tec, rec, flags);
		if (health != canbus::Health::ok)
		{
			{
				Lock l;
				shared.counters.canReinitialisations++;
			}
			if (health == canbus::Health::failed)
			{
				canReady = false;
				LOGE("%s: couldn't be put right - restarting it", canbus::name(controller));
			}
			return;
		}

		{
			Lock l;
			shared.tec = tec;
			shared.rec = rec;
			shared.eflg = flags;
		}
		if (tec > 0 || rec > 0 || flags != 0)
		{
			LOGI("CAN: error counters TX %u, RX %u, flags 0x%02X", tec, rec, flags);
		}

		uint32_t heard, inverterFrames;
		{
			Lock l;
			heard = lastInverterMillis;
			inverterFrames = shared.counters.inverterFrames;
		}
		if (inverterFrames == 0)
		{
			LOGI("CAN: nothing heard from the inverter yet");
		}
		else if ((uint32_t)(millis() - heard) > static_cast<uint32_t>(setting(S_CAN_HEALTH_MS)))
		{
			LOGI("CAN: last frame from the inverter %" PRIu32 " ms ago", (uint32_t)(millis() - heard));
		}
	}

	/*
	Consumes incoming frames.  We don't act on them; they're kept per ID for the panel, web and
	Modbus, and printed at log level Debug.
	*/
	void checkReceive()
	{
		// Bounded, so a chatty bus can't hold up the loop
		CanFrame f;
		bool remoteRequest = false;
		for (uint8_t i = 0; i < 16 && canbus::receive(f, remoteRequest); i++)
		{
			const uint32_t now = millis();
			lastRx = now;
			{
				Lock l;
				shared.counters.inverterFrames++;
				lastInverterMillis = now;
				int8_t slot = -1;
				for (uint8_t j = 0; j < rxCount; j++)
				{
					if (rxTable[j].frame.id == f.id && rxTable[j].frame.extended == f.extended) slot = static_cast<int8_t>(j);
				}
				if (slot < 0 && rxCount < RX_TABLE_SIZE)
				{
					slot = static_cast<int8_t>(rxCount++);
					rxTable[slot].count = 0;
				}
				if (slot >= 0)
				{
					rxTable[slot].frame = f;
					rxTable[slot].count++;
					rxTable[slot].lastMs = now;
				}
			}

			if (logcfg::level >= logcfg::DEBUG)
			{
				char hex[3 * 8 + 1] = "";
				for (uint8_t b = 0; b < f.len; b++) snprintf(hex + b * 3, 4, " %02X", f.data[b]);
				LOGD("CAN RX 0x%0*" PRIX32 " %s [%u]%s", f.extended ? 8 : 3, f.id, f.extended ? "Extended" : "Standard", f.len,
					 remoteRequest ? " REMOTE REQUEST FRAME" : hex);
			}
		}
	}

	// =========================================================================================
	// BMS
	// =========================================================================================
	void printRawFrame(const uint8_t* frame)
	{
		if (logcfg::level < logcfg::DEBUG) return;
		// In lines of 35 bytes: the log's line buffer is 256 characters
		for (size_t start = 0; start < AntBms::FRAME_LENGTH; start += 35)
		{
			char line[3 * 35 + 1];
			size_t n = 0;
			for (size_t i = start; i < start + 35 && i < AntBms::FRAME_LENGTH; i++)
			{
				n += snprintf(line + n, sizeof(line) - n, " %02X", frame[i]);
			}
			LOGD("BMS raw %3u:%s", (unsigned)start, line);
		}
	}

	void printStatus(const AntBms::Status& s)
	{
		if (logcfg::level < logcfg::DEBUG) return;
		LOGD("--- BMS Status ---");
		LOGD("totalVoltage = %.1f V, current = %.1f A (as reported by the ANT BMS), power = %" PRId32 " W, soc = %u %%",
			 s.totalVoltageDeciVolts / 10.0f, s.currentDeciAmps / 10.0f, s.powerWatts, s.soc);
		for (size_t i = 0; i < s.cells; i += 8)
		{
			char line[8 * 7 + 1];
			size_t n = 0;
			for (size_t j = i; j < i + 8 && j < s.cells; j++) n += snprintf(line + n, sizeof(line) - n, " %.3f", s.cellMillivolts[j] / 1000.0f);
			LOGD("cells %2u-%2u:%s", (unsigned)(i + 1), (unsigned)((i + 8 < s.cells ? i + 8 : s.cells)), line);
		}
		LOGD("max %.3f V (cell %u), min %.3f V (cell %u), delta %.3f V, average %.3f V", s.maxCellMillivolts / 1000.0f,
			 s.cellWithHighestVoltage, s.minCellMillivolts / 1000.0f, s.cellWithLowestVoltage,
			 (s.maxCellMillivolts - s.minCellMillivolts) / 1000.0f, s.averageCellMillivolts / 1000.0f);
		LOGD("capacity %.3f Ah, remaining %.3f Ah, cycled %.3f Ah, BMS uptime %" PRIu32 " s",
			 s.totalCapacityMicroAmpHours / 1000000.0, s.capacityRemainingMicroAmpHours / 1000000.0,
			 s.cycleCapacityMilliAmpHours / 1000.0, s.uptimeSeconds);
		LOGD("temperatures (MOSFET, balancer, 1-4) = %d, %d, %d, %d, %d, %d C", s.temperatures[0], s.temperatures[1],
			 s.temperatures[2], s.temperatures[3], s.temperatures[4], s.temperatures[5]);
		LOGD("charge MOSFET %u (%s), discharge MOSFET %u (%s), balancer %u (%s)", s.chargeMosfetStatus,
			 AntBms::chargeMosfetStatusText(s.chargeMosfetStatus), s.dischargeMosfetStatus,
			 AntBms::dischargeMosfetStatusText(s.dischargeMosfetStatus), s.balancerStatus, AntBms::balancerStatusText(s.balancerStatus));
	}

	/*
	Validates a complete frame and, if good, makes it the latest status.
	*/
	void processBmsFrame(const uint8_t* frame, bool fromTest)
	{
		const uint8_t cells = static_cast<uint8_t>(setting(S_CELLS));
		AntBms::Status decoded;
		const AntBms::FrameResult result = AntBms::decode(frame, cells, decoded);

		printRawFrame(frame);

		switch (result)
		{
		case AntBms::FrameResult::Ok:
			if (!setting(S_POWER_FROM_BMS))
			{
				// Derive power as volts * amps: (0.1 V * 0.1 A) / 100 = W
				decoded.powerWatts = ((int32_t)decoded.totalVoltageDeciVolts * decoded.currentDeciAmps) / 100;
			}
			{
				Lock l;
				shared.status = decoded;
				shared.haveStatus = true;
				shared.testBattery = fromTest;
				shared.counters.bmsValidFrames++;
				statusMillis = millis();
			}
			// Invert LED
			digitalWrite(PIN_STATUS_LED, digitalRead(PIN_STATUS_LED) == LOW ? HIGH : LOW);
			printStatus(decoded);
			break;

		case AntBms::FrameResult::BadChecksum:
			{
				Lock l;
				shared.counters.bmsBadChecksum++;
			}
			LOGI("BMS: frame rejected, checksum 0x%04X expected 0x%04X", AntBms::frameChecksum(frame), AntBms::calculateChecksum(frame));
			break;

		case AntBms::FrameResult::BadCellCount:
			{
				Lock l;
				shared.counters.bmsBadCellCount++;
				shared.lastBadCellCount = frame[123];
			}
			LOGE("BMS: frame rejected, reports %u cells but the Cells setting is %u", frame[123], cells);
			break;

		case AntBms::FrameResult::BadHeader:
			// Can't happen, the parser only completes frames with a good header
			break;
		}
	}

	void handleBmsByte(uint8_t byte, bool fromTest)
	{
		if (parser.feed(byte))
		{
			processBmsFrame(parser.frame(), fromTest);
		}
	}

	/*
	Feeds every waiting byte from the BMS into the frame parser.  Never waits for data.
	While the test battery is on, real bytes are read and dropped.
	*/
	void serviceBmsUart(bool testOn)
	{
		static uint32_t lastByteMillis = 0;

		int available = bmsSerial.available();
		while (available-- > 0)
		{
			const int c = bmsSerial.read();
			if (c < 0)
			{
				break;
			}
			if (testOn)
			{
				continue;
			}
			lastByteMillis = millis();
			handleBmsByte((uint8_t)c, false);
		}

		// The line went quiet part way through a frame, so the rest isn't coming
		if (!testOn && parser.bytesInProgress() > 0 &&
			(uint32_t)(millis() - lastByteMillis) > static_cast<uint32_t>(setting(S_BMS_GAP_MS)))
		{
			const size_t abandoned = parser.abandonPartialFrame();
			{
				Lock l;
				shared.counters.bmsPartialFrames++;
			}
			LOGI("BMS: incomplete frame, %u of %u bytes received", (unsigned)abandoned, (unsigned)AntBms::FRAME_LENGTH);
		}
	}

	/*
	Asks the BMS for a status frame.  The reply is picked up by serviceBmsUart() as it arrives.
	*/
	void requestBmsStatus()
	{
		if (setting(S_BMS_REQUESTS))
		{
			// 6 bytes fit in the UART hardware FIFO, so this returns immediately
			bmsSerial.write(AntBms::REQUEST_COMMAND, sizeof(AntBms::REQUEST_COMMAND));
		}
	}

	void feedTestFrame()
	{
		TestBattery::Params p;
		p.cells = static_cast<uint8_t>(setting(S_CELLS));
		p.cellMillivolts = static_cast<uint16_t>(setting(S_TEST_CELL_MV));
		p.spreadMillivolts = static_cast<uint16_t>(setting(S_TEST_SPREAD_MV));
		p.soc = static_cast<uint8_t>(setting(S_TEST_SOC));
		p.currentDeciAmps = static_cast<int16_t>(setting(S_TEST_CURRENT));
		p.antCurrentPositiveIsCharge = setting(S_CURRENT_SIGN) != 0;
		p.temperatureC = static_cast<int8_t>(setting(S_TEST_TEMP));
		p.chargeMosfetOn = setting(S_TEST_CHG_MOS) != 0;
		p.dischargeMosfetOn = setting(S_TEST_DIS_MOS) != 0;
		p.uptimeSeconds = millis() / 1000;
		uint8_t frame[AntBms::FRAME_LENGTH];
		TestBattery::buildFrame(p, frame);
		for (size_t i = 0; i < sizeof(frame); i++)
		{
			handleBmsByte(frame[i], true);
		}
	}

	// =========================================================================================
	// The send cycle
	// =========================================================================================
	void logCycle(const AntBms::Status& st, size_t sent, size_t count, int16_t currentDeciAmps, uint32_t age,
				  const LithiumCan::Summary* lithium, int16_t temperatureDeciC)
	{
		if (logcfg::level < logcfg::INFO) return;
		char extra[64] = "";
		if (lithium)
		{
			snprintf(extra, sizeof(extra), " | chg %s %uW dis %s %uW", lithium->chargeAllowed ? "on" : "OFF", lithium->chargePowerWatts,
					 lithium->dischargeAllowed ? "on" : "OFF", lithium->dischargePowerWatts);
		}
		LOGI("CAN %u/%u sent | %.1fV %.1fA %u%% | cells %.3f-%.3fV | %.1fC | BMS age %" PRIu32 "ms%s%s", (unsigned)sent,
			 (unsigned)count, st.totalVoltageDeciVolts / 10.0f, currentDeciAmps / 10.0f, st.soc, st.minCellMillivolts / 1000.0f,
			 st.maxCellMillivolts / 1000.0f, temperatureDeciC / 10.0f, age, extra, setting(S_TEST_BATTERY) ? " | TEST BATTERY" : "");
	}

	/*
	Sends the full set of CAN frames from the latest BMS status, as long as that status is fresh.
	In the 29-bit modes, once it goes stale, it first sends STALE_WIND_DOWN_CYCLES cycles saying nothing
	is allowed (flags clear, 0 W), then goes silent.  ME3000 Pylon goes silent straight away, as always.
	Returns true when frames were due and every one of them failed.
	*/
	bool canSendCycle()
	{
		AntBms::Status st;
		bool have;
		uint32_t age;
		{
			Lock l;
			st = shared.status;
			have = shared.haveStatus;
			age = millis() - statusMillis;
		}

		if (setting(S_PAUSE_CAN))
		{
			setTx(battery::TxState::paused);
			LOGI("CAN: paused from the Debugging menu, nothing sent");
			return false;
		}
		if (activeListenOnly)
		{
			setTx(battery::TxState::listening);
			return false;
		}
		if (!have)
		{
			windDownLeft = 0;
			setTx(battery::TxState::waiting);
			LOGI("CAN: waiting for the first valid BMS frame, nothing sent");
			return false;
		}

		const bool pylon = activeMode == InverterMode::me3000Pylon;
		bool withdraw = false;
		if (age > static_cast<uint32_t>(setting(S_BMS_STALE_MS)))
		{
			if (pylon || windDownLeft == 0)
			{
				windDownLeft = 0;
				{
					Lock l;
					shared.counters.canCyclesSkippedStale++;
					shared.tx = battery::TxState::stale;
				}
				LOGE("CAN: BMS data is %" PRIu32 " ms old, nothing sent so the inverter fails safe", age);
				return false;
			}
			windDownLeft--;
			withdraw = true;
			LOGE("CAN: BMS data is %" PRIu32 " ms old - telling the inverter nothing is allowed (%u more), then silence",
				 age, windDownLeft);
		}
		else
		{
			windDownLeft = LithiumCan::STALE_WIND_DOWN_CYCLES;
		}

		CanFrame frames[LithiumCan::MAX_FRAMES > PylonCan::FRAME_COUNT ? LithiumCan::MAX_FRAMES : PylonCan::FRAME_COUNT];
		size_t frameCount = 0;
		int16_t currentDeciAmps = 0;
		int16_t temperatureDeciC = 0;
		LithiumCan::Summary summary = {};

		if (pylon)
		{
			const PylonCan::Settings ps = {
				setting(S_CAN_PROFILE) ? PylonCan::Profile::PylonSpec : PylonCan::Profile::Legacy,
				static_cast<uint8_t>(setting(S_CELLS)),
				static_cast<uint16_t>(setting(S_CVL)),
				static_cast<uint16_t>(setting(S_DVL)),
				static_cast<int16_t>(setting(S_CCL)),
				static_cast<int16_t>(setting(S_DCL)),
				setting(S_CURRENT_SIGN) != 0,
				setting(S_FLAGS_FROM_BMS) != 0,
				static_cast<uint16_t>(setting(S_SOH)),
			};
			PylonCan::Frame pf[PylonCan::FRAME_COUNT];
			frameCount = PylonCan::buildFrames(st, ps, pf);
			for (size_t i = 0; i < frameCount; i++)
			{
				frames[i].id = pf[i].id;
				frames[i].extended = false;
				frames[i].len = pf[i].len;
				memcpy(frames[i].data, pf[i].data, 8);
			}
			currentDeciAmps = PylonCan::batteryCurrentDeciAmps(st, ps);
			temperatureDeciC = PylonCan::batteryTemperatureDeciCelsius(st, ps.profile);
			summary.chargeAllowed = !ps.chargeDischargeEnableFromBms || ps.profile == PylonCan::Profile::Legacy ||
									st.chargeMosfetStatus == AntBms::MOSFET_STATUS_ON;
			summary.dischargeAllowed = !ps.chargeDischargeEnableFromBms || ps.profile == PylonCan::Profile::Legacy ||
									   st.dischargeMosfetStatus == AntBms::MOSFET_STATUS_ON;
		}
		else
		{
			const LithiumCan::Settings ls = {
				activeMode == InverterMode::smile5 ? LithiumCan::Variant::Smile5 : LithiumCan::Variant::SofarGeneralLithium,
				static_cast<uint8_t>(setting(S_CELLS)),
				static_cast<uint16_t>(setting(S_CVL)),
				static_cast<uint16_t>(setting(S_DVL)),
				static_cast<int16_t>(setting(S_CCL)),
				static_cast<int16_t>(setting(S_DCL)),
				setting(S_CURRENT_SIGN) != 0,
				setting(S_FLAGS_FROM_BMS) != 0,
				static_cast<uint8_t>(setting(S_TYPE_CODE)),
				static_cast<uint8_t>(setting(S_MODULES)),
				setting(S_ANNOUNCE) != 0,
				setting(S_EXTRA_FRAMES) != 0,
				setting(S_S5_STATUS_FRAME) != 0,
				static_cast<uint8_t>(setting(S_S5_STATUS_VALUE)),
				withdraw,
			};
			frameCount = LithiumCan::buildFrames(st, ls, guard, frames, &summary);
			currentDeciAmps = LithiumCan::batteryCurrentDeciAmps(st, ls);
			temperatureDeciC = PylonCan::batteryTemperatureDeciCelsius(st, PylonCan::Profile::PylonSpec);
		}

		battery::FrameRecord records[sizeof(frames) / sizeof(frames[0])];
		size_t sent = 0;
		for (size_t i = 0; i < frameCount; i++)
		{
			const CanFrame& f = frames[i];
			const char* reason = "";
			const bool ok = canbus::send(f, static_cast<uint8_t>(setting(S_CAN_ATTEMPTS)), &reason);
			records[i] = { f, ok };

			LOGD("CAN TX 0x%0*" PRIX32 " [%u] %02X %02X %02X %02X %02X %02X %02X %02X %s", f.extended ? 8 : 3, f.id, f.len,
				 f.data[0], f.data[1], f.data[2], f.data[3], f.data[4], f.data[5], f.data[6], f.data[7], ok ? "OK" : reason);

			if (ok)
			{
				sent++;
			}
			else
			{
				LOGE("CAN: frame 0x%0*" PRIX32 " failed after %ld attempts (%s)", f.extended ? 8 : 3, f.id,
					 static_cast<long>(setting(S_CAN_ATTEMPTS)), reason);
			}
		}

		const uint32_t now = millis();
		lastTx = now;
		{
			Lock l;
			if (sent == frameCount) shared.counters.canCyclesOk++;
			else shared.counters.canCyclesFailed++;
			shared.counters.canFramesSent += sent;
			shared.counters.canFramesFailed += frameCount - sent;
			shared.tx = withdraw ? battery::TxState::windingDown : battery::TxState::sending;
			shared.lastSent = static_cast<uint8_t>(sent);
			shared.lastTotal = static_cast<uint8_t>(frameCount);
			shared.sentCurrentDeciAmps = currentDeciAmps;
			shared.sentTemperatureDeciC = temperatureDeciC;
			shared.chargeAllowed = summary.chargeAllowed;
			shared.dischargeAllowed = summary.dischargeAllowed;
			shared.chargeWatts = summary.chargePowerWatts;
			shared.dischargeWatts = summary.dischargePowerWatts;
			shared.modules = summary.modules;
			lastCycleMillis = now;
			memcpy(cycleFrames, records, sizeof(records[0]) * frameCount);
			cycleFrameCount = static_cast<uint8_t>(frameCount);
		}

		logCycle(st, sent, frameCount, currentDeciAmps, age, pylon ? nullptr : &summary, temperatureDeciC);
		return frameCount > 0 && sent == 0;
	}

	// =========================================================================================
	// The task
	// =========================================================================================
	void configureWatchdog()
	{
		esp_task_wdt_config_t config = {};
		config.timeout_ms = static_cast<uint32_t>(setting(S_WATCHDOG_S)) * 1000;
		config.idle_core_mask = 0;
		config.trigger_panic = true;
		if (esp_task_wdt_reconfigure(&config) != ESP_OK)
		{
			esp_task_wdt_init(&config);
		}
		esp_task_wdt_add(nullptr);
	}

	void taskMain(void*)
	{
		configureWatchdog();
		// Changing it needs a restart
		if (setting(S_CAN_CONTROLLER) == canbus::CONTROLLER_AUTO)
		{
			controller = canbus::detect();
			LOGF("CAN controller (Auto): %s", controller == canbus::Controller::mcp2515
				 ? "found an MCP2515 - using it" : "no MCP2515 answering - using ESP32 TWAI (GPIO4 TX, GPIO33 RX)");
		}
		else
		{
			controller = static_cast<canbus::Controller>(setting(S_CAN_CONTROLLER));
		}
		{
			Lock l;
			shared.controller = static_cast<uint8_t>(controller);
		}

		uint32_t lastBmsRequest = 0;
		uint32_t lastTestFrame = 0;
		uint32_t lastCanSend = 0;
		uint32_t lastCanHealthCheck = millis();
		uint32_t lastInitAttempt = millis() - CAN_INIT_RETRY_MS;	// First attempt straight away
		uint32_t initFailures = 0;

		for (;;)
		{
			const uint32_t passStart = millis();
			esp_task_wdt_reset();

			// The inverter or one shot setting changed: restart CAN with them
			if (settings::version() != settingsVersion)
			{
				settingsVersion = settings::version();
				if (canReady && (modeSetting() != activeMode || (setting(S_CAN_ONE_SHOT) != 0) != activeOneShot ||
								 (setting(S_LISTEN_ONLY) != 0) != activeListenOnly))
				{
					LOGF("CAN: settings changed - restarting the %s", canbus::name(controller));
					{
						Lock l;
						rxCount = 0;
						cycleFrameCount = 0;
					}
					canReady = canInit();
				}
			}

			if (!canReady)
			{
				if (checkTimer(&lastInitAttempt, CAN_INIT_RETRY_MS))
				{
					canReady = canInit();
					if (!canReady)
					{
						initFailures++;
						setTx(battery::TxState::canFault);
						if (initFailures == 1 || initFailures % 30 == 0)
						{
							LOGE("%s won't start (%lu tries) - check its wiring and 5V supply; retrying every %lus", canbus::name(controller),
								 static_cast<unsigned long>(initFailures), static_cast<unsigned long>(CAN_INIT_RETRY_MS / 1000));
						}
					}
					else
					{
						setTx(battery::TxState::waiting);
					}
				}
			}

			// Consume whatever the BMS has sent since last time
			const bool testOn = setting(S_TEST_BATTERY) != 0;
			if (testOn != testWasOn)
			{
				// Never let a reading from one source go out after switching to the other: forget it,
				// and CAN waits for the first frame from the new source.
				parser.abandonPartialFrame();
				{
					Lock l;
					shared.haveStatus = false;
				}
				windDownLeft = 0;
				testWasOn = testOn;
				LOGF("Test battery %s", testOn ? "ON - real BMS frames are ignored" : "off - waiting for the real BMS");
			}
			serviceBmsUart(testOn);

			if (operationEnabled())
			{
				if (testOn)
				{
					if (checkTimer(&lastTestFrame, TEST_FRAME_INTERVAL_MS)) feedTestFrame();
				}
				else if (checkTimer(&lastBmsRequest, static_cast<uint32_t>(setting(S_BMS_REQUEST_MS))))
				{
					requestBmsStatus();
				}

				if (canReady && checkTimer(&lastCanSend, static_cast<uint32_t>(setting(S_CAN_SEND_MS))))
				{
					// Every frame failed: if TWAI has gone bus-off, start its recovery now rather than at
					// the next health check (up to 5 s away).  Returns at once; logs only if it acts.
					if (canSendCycle() && controller == canbus::Controller::twai)
					{
						canbus::recoverIfBusOff();
					}
				}
			}
			else if (canReady)
			{
				setTx(battery::TxState::stopped);
			}

			if (canReady)
			{
				// Consume anything the inverter sent us
				checkReceive();

				if (checkTimer(&lastCanHealthCheck, static_cast<uint32_t>(setting(S_CAN_HEALTH_MS))))
				{
					canHealthCheck();
				}
			}

			// Last resort: the main loop (panel, WiFi, web) has stopped running altogether
			if (MAIN_LOOP_STALL_RESTART_SECONDS > 0 && (uint32_t)(millis() - mainLoopMillis) > MAIN_LOOP_STALL_RESTART_SECONDS * 1000UL)
			{
				LOGE("Main loop hasn't run for %lus - restarting", static_cast<unsigned long>(MAIN_LOOP_STALL_RESTART_SECONDS));
				delay(200);
				ESP.restart();
			}

			const uint32_t passMs = millis() - passStart;
			{
				Lock l;
				if (passMs > shared.taskLoopMaxMs) shared.taskLoopMaxMs = passMs;
			}

			// Let lower priority tasks (the main loop, idle) run
			vTaskDelay(1);
		}
	}
}

namespace battery
{
	void begin(bool safeMode)
	{
		mainLoopMillis = millis();
		if (safeMode)
		{
			setTx(TxState::canFault);
			return;
		}

		// UART 2 for the BMS.  A generous receive buffer means a slow pass never loses bytes.
		bmsSerial.setRxBufferSize(1024);
		bmsSerial.begin(BMS_BAUD_RATE, SERIAL_8N1, PIN_BMS_RX, PIN_BMS_TX);

		pinMode(PIN_STATUS_LED, OUTPUT);
		// Held high by 3.3V to enable, pulled down internally otherwise
		pinMode(PIN_RUN_ENABLE, INPUT_PULLDOWN);

		shared.tx = TxState::starting;
		shared.lastCycleAgeMs = UINT32_MAX;

		// Core 1 (with the main loop), but at a higher priority, so it runs whenever it wants to.
		// WiFi and the TCP/IP stack run on core 0.
		xTaskCreatePinnedToCore(taskMain, "battery", 8192, nullptr, 5, &taskHandle, 1);
		LOGF("Battery task started");
	}

	void mainLoopAlive()
	{
		mainLoopMillis = millis();
	}

	Snapshot snapshot()
	{
		Snapshot s;
		uint32_t now;
		{
			Lock l;
			s = shared;
			now = millis();
			s.statusAgeMs = s.haveStatus ? now - statusMillis : UINT32_MAX;
			s.lastCycleAgeMs = lastCycleMillis ? now - lastCycleMillis : UINT32_MAX;
			s.inverterAgeMs = s.counters.inverterFrames ? now - lastInverterMillis : UINT32_MAX;
			s.bmsDiscardedBytes = parser.discardedBytes();
		}
		return s;
	}

	uint8_t lastCycle(FrameRecord* out, uint8_t max)
	{
		Lock l;
		const uint8_t n = cycleFrameCount < max ? cycleFrameCount : max;
		memcpy(out, cycleFrames, sizeof(FrameRecord) * n);
		return n;
	}

	uint8_t received(RxSummary* out, uint8_t max)
	{
		uint8_t n = 0;
		{
			Lock l;
			const uint32_t now = millis();
			for (uint8_t i = 0; i < rxCount && n < max; i++)
			{
				out[n++] = { rxTable[i].frame, rxTable[i].count, now - rxTable[i].lastMs };
			}
		}
		// Lowest ID first (standard IDs before extended)
		for (uint8_t i = 1; i < n; i++)
		{
			for (uint8_t j = i; j > 0; j--)
			{
				const uint64_t a = (static_cast<uint64_t>(out[j - 1].frame.extended) << 32) | out[j - 1].frame.id;
				const uint64_t b = (static_cast<uint64_t>(out[j].frame.extended) << 32) | out[j].frame.id;
				if (a <= b) break;
				const RxSummary t = out[j];
				out[j] = out[j - 1];
				out[j - 1] = t;
			}
		}
		return n;
	}

	void resetCounters()
	{
		Lock l;
		shared.counters = {};
		shared.taskLoopMaxMs = 0;
		rxCount = 0;
	}

	uint32_t lastTxMs() { return lastTx; }
	uint32_t lastRxMs() { return lastRx; }

	const char* txStateName(TxState s)
	{
		switch (s)
		{
		case TxState::starting: return "starting";
		case TxState::canFault: return "CAN fault";
		case TxState::stopped: return "stopped (pin)";
		case TxState::waiting: return "waiting for BMS";
		case TxState::sending: return "sending";
		case TxState::stale: return "BMS stale";
		case TxState::paused: return "paused";
		case TxState::listening: return "listening only";
		case TxState::windingDown: return "stale: 0 allowed";
		}
		return "?";
	}

	const char* inverterName(InverterMode m)
	{
		switch (m)
		{
		case InverterMode::me3000Pylon: return "ME3000SP Pylon";
		case InverterMode::me3000GeneralLithium: return "ME3000SP General Lithium";
		case InverterMode::smile5: return "SMILE5";
		}
		return "?";
	}
}
