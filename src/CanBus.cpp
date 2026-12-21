/*
CanBus.cpp - see CanBus.h

The MCP2515 part is the code AntBmsToCan has run since 2023, moved here unchanged apart from
listen-only mode.  The TWAI part uses ESP-IDF's long-standing TWAI driver (driver/twai.h), whose
workarounds for the ESP32's CAN errata are switched on in the Arduino core's build.

This file is part of AntBmsToCan which is released under GNU GENERAL PUBLIC LICENSE.
See file LICENSE or go to https://choosealicense.com/licenses/gpl-3.0/ for full license details.
*/

#include "CanBus.h"

#include <Arduino.h>
#include <SPI.h>
#include <driver/twai.h>
#include <initializer_list>
#include <inttypes.h>
#include <mcp_can.h>
#include <string.h>

#include "config.h"
#include "pins.h"
#include "Log.h"

namespace
{
	canbus::Config current = { canbus::Controller::mcp2515, 500, true, false };

	// =========================================================================================
	// MCP2515
	// =========================================================================================

	// MCP2515 registers and bits we inspect directly (the MCP_CAN library keeps its register access private)
	constexpr uint8_t MCP2515_SPI_RESET = 0xC0;
	constexpr uint8_t MCP2515_SPI_WRITE = 0x02;
	constexpr uint8_t MCP2515_SPI_READ = 0x03;
	constexpr uint8_t MCP2515_REG_CNF1 = 0x2A;
	constexpr uint8_t MCP2515_MODE_MASK = 0xE0;
	constexpr uint8_t MCP2515_MODE_CONFIG = 0x80;		// The mode after a reset
	constexpr uint8_t MCP2515_SPI_BIT_MODIFY = 0x05;
	constexpr uint8_t MCP2515_REG_CANSTAT = 0x0E;
	constexpr uint8_t MCP2515_REG_CANCTRL = 0x0F;
	constexpr uint8_t MCP2515_TXB_ABTF = 0x40;		// Message aborted
	constexpr uint8_t MCP2515_TXB_MLOA = 0x20;		// Message lost arbitration
	constexpr uint8_t MCP2515_TXB_TXERR = 0x10;		// Transmission error (incl. no ACK)
	constexpr uint8_t MCP2515_TXB_TXREQ = 0x08;		// Transmit pending
	const uint8_t TXB_CTRL[3] = { MCP_TXB0CTRL, MCP_TXB1CTRL, MCP_TXB2CTRL };

	MCP_CAN can0(PIN_CAN_CS);

	const char* mcpResultText(uint8_t canResult)
	{
		switch (canResult)
		{
		case CAN_OK: return "CAN_OK";
		case CAN_FAILINIT: return "CAN_FAILINIT";
		case CAN_FAILTX: return "CAN_FAILTX";
		case CAN_MSGAVAIL: return "CAN_MSGAVAIL";
		case CAN_NOMSG: return "CAN_NOMSG";
		case CAN_CTRLERROR: return "CAN_CTRLERROR";
		case CAN_GETTXBFTIMEOUT: return "CAN_GETTXBFTIMEOUT";
		case CAN_SENDMSGTIMEOUT: return "CAN_SENDMSGTIMEOUT";
		case CAN_FAIL: return "CAN_FAIL";
		}
		return "UNKNOWN";
	}

	// Direct MCP2515 register access over SPI, matching the MCP_CAN library's own SPI settings.
	// Used only for status the library doesn't expose.
	uint8_t mcpReadRegister(uint8_t address)
	{
		SPI.beginTransaction(SPISettings(10000000, MSBFIRST, SPI_MODE0));
		digitalWrite(PIN_CAN_CS, LOW);
		SPI.transfer(MCP2515_SPI_READ);
		SPI.transfer(address);
		const uint8_t value = SPI.transfer(0x00);
		digitalWrite(PIN_CAN_CS, HIGH);
		SPI.endTransaction();
		return value;
	}

	void mcpWriteRegister(uint8_t address, uint8_t value)
	{
		SPI.beginTransaction(SPISettings(10000000, MSBFIRST, SPI_MODE0));
		digitalWrite(PIN_CAN_CS, LOW);
		SPI.transfer(MCP2515_SPI_WRITE);
		SPI.transfer(address);
		SPI.transfer(value);
		digitalWrite(PIN_CAN_CS, HIGH);
		SPI.endTransaction();
	}

	/*
	Is there an MCP2515 on the SPI pins?  Resets it (it comes up in configuration mode, CANSTAT = 0x80),
	then writes two patterns to CNF1 and reads them back.  Floating or stuck MISO lines can't pass all
	three.  Harmless to a real one: begin() resets and configures it again straight after.
	*/
	bool mcpPresent()
	{
		SPI.beginTransaction(SPISettings(10000000, MSBFIRST, SPI_MODE0));
		digitalWrite(PIN_CAN_CS, LOW);
		SPI.transfer(MCP2515_SPI_RESET);
		digitalWrite(PIN_CAN_CS, HIGH);
		SPI.endTransaction();
		delay(5);		// Oscillator start-up after reset (128 cycles; a few ms is plenty)

		if ((mcpReadRegister(MCP2515_REG_CANSTAT) & MCP2515_MODE_MASK) != MCP2515_MODE_CONFIG)
		{
			return false;
		}
		for (const uint8_t pattern : { static_cast<uint8_t>(0x55), static_cast<uint8_t>(0xAA) })
		{
			mcpWriteRegister(MCP2515_REG_CNF1, pattern);
			if (mcpReadRegister(MCP2515_REG_CNF1) != pattern)
			{
				return false;
			}
		}
		mcpWriteRegister(MCP2515_REG_CNF1, 0x00);
		return true;
	}

	void mcpBitModify(uint8_t address, uint8_t mask, uint8_t value)
	{
		SPI.beginTransaction(SPISettings(10000000, MSBFIRST, SPI_MODE0));
		digitalWrite(PIN_CAN_CS, LOW);
		SPI.transfer(MCP2515_SPI_BIT_MODIFY);
		SPI.transfer(address);
		SPI.transfer(mask);
		SPI.transfer(value);
		digitalWrite(PIN_CAN_CS, HIGH);
		SPI.endTransaction();
	}

	/*
	(Re)initialises the MCP2515: the inverter's bit rate, 8 MHz crystal, receive everything (standard
	and extended IDs), one shot mode as configured, normal (or listen-only) mode.
	*/
	bool mcpBegin(const canbus::Config& c)
	{
		uint8_t result = can0.begin(MCP_ANY, c.kbps == 250 ? CAN_250KBPS : CAN_500KBPS, MCP2515_CRYSTAL);
		if (result != CAN_OK)
		{
			LOGE("MCP2515: initialisation failed (%s)", mcpResultText(result));
			return false;
		}

		result = c.oneShot ? can0.enOneShotTX() : can0.disOneShotTX();
		if (result != CAN_OK)
		{
			LOGE("MCP2515: couldn't set one shot mode");
			return false;
		}

		// Set NORMAL mode, we are in loopback mode by default.
		result = can0.setMode(c.listenOnly ? MCP_LISTENONLY : MCP_NORMAL);
		if (result != MCP2515_OK)
		{
			LOGE("MCP2515: couldn't enter %s mode", c.listenOnly ? "listen-only" : "normal");
			return false;
		}
		return true;
	}

	/*
	Cancels any transmit buffer still pending from an earlier timed out send (so stale frames are never
	sent late) and returns the index of the buffer the MCP_CAN library will use next, or -1 if none is free.
	*/
	int8_t mcpPrepareTxBuffer()
	{
		for (uint8_t i = 0; i < 3; i++)
		{
			if (mcpReadRegister(TXB_CTRL[i]) & MCP2515_TXB_TXREQ)
			{
				// Clearing TXREQ requests an abort of just this buffer
				mcpBitModify(TXB_CTRL[i], MCP2515_TXB_TXREQ, 0);
			}
		}

		// The library picks the first buffer without TXREQ set
		for (uint8_t i = 0; i < 3; i++)
		{
			if ((mcpReadRegister(TXB_CTRL[i]) & MCP2515_TXB_TXREQ) == 0)
			{
				return (int8_t)i;
			}
		}
		return -1;
	}

	/*
	In one shot mode the MCP_CAN library reports CAN_OK as soon as the MCP2515 has finished its single
	attempt, whether or not that attempt succeeded.  So after each send we read the transmit buffer's
	control register ourselves to see whether it was aborted, lost arbitration or hit a bus error (e.g. no ACK).
	*/
	bool mcpSend(const CanFrame& frame, uint8_t attempts, const char** reason)
	{
		uint8_t data[8];
		memcpy(data, frame.data, sizeof(data));

		uint8_t result = CAN_FAIL;
		for (uint8_t attempt = 1; attempt <= attempts; attempt++)
		{
			const int8_t buffer = mcpPrepareTxBuffer();

			result = can0.sendMsgBuf(frame.id, frame.extended ? 1 : 0, frame.len, data);

			if (result == CAN_OK && buffer >= 0)
			{
				const uint8_t ctrl = mcpReadRegister(TXB_CTRL[buffer]);
				if (ctrl & (MCP2515_TXB_ABTF | MCP2515_TXB_MLOA | MCP2515_TXB_TXERR))
				{
					result = CAN_FAILTX;
				}
			}

			if (result == CAN_OK)
			{
				return true;
			}

			LOGD("CAN: 0x%03" PRIX32 " attempt %u failed (%s)", frame.id, attempt, mcpResultText(result));
		}

		*reason = mcpResultText(result);
		return false;
	}

	bool mcpReceive(CanFrame& f, bool& remoteRequest)
	{
		if (can0.checkReceive() != CAN_MSGAVAIL)
		{
			return false;
		}
		INT32U rxId;
		INT8U ext;
		INT8U len;
		INT8U rxBuf[16];				// MCP_CAN copies DLC & 0x0F bytes (up to 15), not just 8
		const uint8_t result = can0.readMsgBuf(&rxId, &ext, &len, rxBuf);
		if (result != CAN_OK)
		{
			LOGE("CAN: read failed (%s)", mcpResultText(result));
			return false;
		}
		remoteRequest = (rxId & 0x40000000) != 0;
		f.id = rxId & 0x1FFFFFFF;
		f.extended = ext != 0;
		f.len = len > 8 ? 8 : len;
		memset(f.data, 0, sizeof(f.data));
		if (!remoteRequest) memcpy(f.data, rxBuf, f.len);
		return true;
	}

	/*
	Makes sure the MCP2515 is still in the right mode with the right settings (it could have been reset
	by a power glitch, for example), re-initialising it if not.
	*/
	canbus::Health mcpCheck(uint8_t& tec, uint8_t& rec, uint8_t& eflg)
	{
		const uint8_t canstat = mcpReadRegister(MCP2515_REG_CANSTAT);
		const uint8_t canctrl = mcpReadRegister(MCP2515_REG_CANCTRL);
		const bool modeOk = (canstat & MODE_MASK) == (current.listenOnly ? MCP_LISTENONLY : MCP_NORMAL);
		const bool oneShotOk = ((canctrl & MODE_ONESHOT) != 0) == current.oneShot;

		if (!modeOk || !oneShotOk)
		{
			LOGE("MCP2515: unexpected state (CANSTAT 0x%02X, CANCTRL 0x%02X), re-initialising", canstat, canctrl);
			return mcpBegin(current) ? canbus::Health::restarted : canbus::Health::failed;
		}

		tec = can0.errorCountTX();
		rec = can0.errorCountRX();
		eflg = can0.getError();
		return canbus::Health::ok;
	}

	// =========================================================================================
	// ESP32 TWAI
	// =========================================================================================
	// Always one shot: each frame is tried once and the driver says whether it got onto the bus and
	// was acknowledged (alerts TX_SUCCESS / TX_FAILED); the battery task's attempts do the retrying, as
	// with the MCP2515.  (With the controller's own retransmission, a frame nobody acknowledges would
	// be repeated for ever and block the next.)
	constexpr uint32_t TWAI_RESULT_WAIT_MS = 20;	// A frame takes ~0.6 ms at 250 kbit/s
	bool twaiInstalled = false;

	const char* twaiError(esp_err_t e) { return esp_err_to_name(e); }

	void twaiEnd()
	{
		if (twaiInstalled)
		{
			twai_stop();
			twai_driver_uninstall();
			twaiInstalled = false;
			canbus::holdTwaiTxRecessive();		// The driver has let go of the pin
		}
	}

	bool twaiBegin(const canbus::Config& c)
	{
		twaiEnd();
		twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT(static_cast<gpio_num_t>(PIN_TWAI_TX), static_cast<gpio_num_t>(PIN_TWAI_RX),
															  c.listenOnly ? TWAI_MODE_LISTEN_ONLY : TWAI_MODE_NORMAL);
		g.tx_queue_len = 1;			// One frame at a time, each checked
		g.rx_queue_len = 32;
		g.alerts_enabled = TWAI_ALERT_TX_SUCCESS | TWAI_ALERT_TX_FAILED | TWAI_ALERT_BUS_OFF | TWAI_ALERT_ERR_PASS |
						   TWAI_ALERT_BUS_RECOVERED;
		const twai_timing_config_t t500 = TWAI_TIMING_CONFIG_500KBITS();
		const twai_timing_config_t t250 = TWAI_TIMING_CONFIG_250KBITS();
		const twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
		esp_err_t e = twai_driver_install(&g, c.kbps == 250 ? &t250 : &t500, &f);
		if (e != ESP_OK)
		{
			LOGE("TWAI: driver install failed (%s)", twaiError(e));
			return false;
		}
		twaiInstalled = true;
		e = twai_start();
		if (e != ESP_OK)
		{
			LOGE("TWAI: start failed (%s)", twaiError(e));
			twaiEnd();
			return false;
		}
		return true;
	}

	// Throws away alerts from earlier, so the next ones belong to the frame about to be sent
	void twaiClearAlerts()
	{
		uint32_t alerts;
		while (twai_read_alerts(&alerts, 0) == ESP_OK) {}
	}

	bool twaiSend(const CanFrame& frame, uint8_t attempts, const char** reason)
	{
		twai_message_t m = {};
		m.identifier = frame.id;
		m.extd = frame.extended ? 1 : 0;
		m.ss = 1;
		m.data_length_code = frame.len;
		memcpy(m.data, frame.data, frame.len);

		*reason = "no result";
		for (uint8_t attempt = 1; attempt <= attempts; attempt++)
		{
			twaiClearAlerts();
			const esp_err_t e = twai_transmit(&m, pdMS_TO_TICKS(5));
			if (e != ESP_OK)
			{
				*reason = twaiError(e);		// e.g. bus-off, or the previous frame still pending
			}
			else
			{
				const uint32_t start = millis();
				bool done = false;
				while (!done && millis() - start < TWAI_RESULT_WAIT_MS)
				{
					uint32_t alerts = 0;
					if (twai_read_alerts(&alerts, pdMS_TO_TICKS(2)) != ESP_OK) continue;
					if (alerts & TWAI_ALERT_TX_SUCCESS) return true;
					if (alerts & TWAI_ALERT_TX_FAILED)
					{
						*reason = "TX_FAILED (no ACK or bus error)";
						done = true;
					}
				}
				if (!done)
				{
					*reason = "no result in time";
					twai_clear_transmit_queue();
				}
			}
			LOGD("CAN: 0x%03" PRIX32 " attempt %u failed (%s)", frame.id, attempt, *reason);
		}
		return false;
	}

	bool twaiReceive(CanFrame& f, bool& remoteRequest)
	{
		twai_message_t m;
		if (!twaiInstalled || twai_receive(&m, 0) != ESP_OK)
		{
			return false;
		}
		remoteRequest = m.rtr != 0;
		f.id = m.identifier & 0x1FFFFFFF;
		f.extended = m.extd != 0;
		f.len = m.data_length_code > 8 ? 8 : m.data_length_code;
		memset(f.data, 0, sizeof(f.data));
		if (!remoteRequest) memcpy(f.data, m.data, f.len);
		return true;
	}

	canbus::Health twaiCheck(uint8_t& tec, uint8_t& rec, uint8_t& state)
	{
		if (!twaiInstalled)
		{
			return twaiBegin(current) ? canbus::Health::restarted : canbus::Health::failed;
		}
		twai_status_info_t s;
		if (twai_get_status_info(&s) != ESP_OK)
		{
			return canbus::Health::failed;
		}
		tec = static_cast<uint8_t>(s.tx_error_counter > 255 ? 255 : s.tx_error_counter);
		rec = static_cast<uint8_t>(s.rx_error_counter > 255 ? 255 : s.rx_error_counter);
		switch (s.state)
		{
		case TWAI_STATE_RUNNING:
			state = 0;
			return canbus::Health::ok;
		case TWAI_STATE_BUS_OFF:
			state = 2;
			LOGE("TWAI: bus-off (TX errors %lu) - recovering", static_cast<unsigned long>(s.tx_error_counter));
			twai_initiate_recovery();		// Waits for 128 x 11 recessive bits, then stops
			return canbus::Health::restarted;
		case TWAI_STATE_RECOVERING:
			state = 3;
			return canbus::Health::ok;
		case TWAI_STATE_STOPPED:
		default:
			state = 1;
			LOGF("TWAI: stopped (after recovery) - starting again");
			return twai_start() == ESP_OK ? canbus::Health::restarted : canbus::Health::failed;
		}
	}
}

namespace canbus
{
	void holdTwaiTxRecessive()
	{
		pinMode(PIN_TWAI_TX, OUTPUT);
		digitalWrite(PIN_TWAI_TX, HIGH);
	}

	Controller detect()
	{
		pinMode(PIN_CAN_CS, OUTPUT);
		digitalWrite(PIN_CAN_CS, HIGH);
		SPI.begin();
		for (uint8_t attempt = 0; attempt < 5; attempt++)		// A module still powering up gets a few goes
		{
			if (mcpPresent())
			{
				return Controller::mcp2515;
			}
			delay(20);
		}
		return Controller::twai;
	}

	bool begin(const Config& config)
	{
		current = config;
		const bool ok = config.controller == Controller::twai ? twaiBegin(config) : mcpBegin(config);
		if (ok)
		{
			LOGF("%s: started at %u kbit/s%s%s", name(config.controller), config.kbps,
				 config.controller == Controller::twai || config.oneShot ? ", one shot" : "",
				 config.listenOnly ? ", LISTEN ONLY (sends nothing, acknowledges nothing)" : "");
		}
		return ok;
	}

	bool send(const CanFrame& frame, uint8_t attempts, const char** reason)
	{
		*reason = "";
		if (current.listenOnly)
		{
			*reason = "listen only";
			return false;
		}
		return current.controller == Controller::twai ? twaiSend(frame, attempts, reason) : mcpSend(frame, attempts, reason);
	}

	bool receive(CanFrame& frame, bool& remoteRequest)
	{
		return current.controller == Controller::twai ? twaiReceive(frame, remoteRequest) : mcpReceive(frame, remoteRequest);
	}

	Health check(uint8_t& txErrors, uint8_t& rxErrors, uint8_t& state)
	{
		txErrors = rxErrors = state = 0;
		return current.controller == Controller::twai ? twaiCheck(txErrors, rxErrors, state) : mcpCheck(txErrors, rxErrors, state);
	}

	void recoverIfBusOff()
	{
		if (current.controller != Controller::twai || !twaiInstalled)
		{
			return;
		}
		twai_status_info_t s;
		if (twai_get_status_info(&s) != ESP_OK)
		{
			return;
		}
		if (s.state == TWAI_STATE_BUS_OFF)
		{
			LOGE("TWAI: bus-off (TX errors %lu) - recovering", static_cast<unsigned long>(s.tx_error_counter));
			twai_initiate_recovery();
		}
		else if (s.state == TWAI_STATE_STOPPED)
		{
			LOGF("TWAI: stopped (after recovery) - starting again");
			twai_start();
		}
	}

	const Config& config() { return current; }

	const char* name(Controller c) { return c == Controller::twai ? "TWAI" : "MCP2515"; }
}
