/*
ModbusTcp.cpp - see ModbusTcp.h.  The connection handling is AlphaRTU2TCP's (one request per client
per pass of the main loop); the registers are AntBmsToCan's own.
*/
#include "ModbusTcp.h"

#include <WiFi.h>
#include <string.h>

#include "config.h"
#include "Battery.h"
#include "Log.h"
#include "Settings.h"
#include "Timing.h"

namespace diag
{
	uint32_t starts();
	uint32_t crashes();
}

namespace
{
	// Modbus TCP frame: 7 byte MBAP header (transaction id, protocol id, length, unit id) + PDU.
	constexpr size_t MBAP_HEADER = 7;
	constexpr size_t MAX_PDU = 253;
	constexpr size_t MAX_ADU = MBAP_HEADER + MAX_PDU;
	constexpr uint32_t CLIENT_IDLE_TIMEOUT_MS = 120000;

	constexpr uint8_t FN_READ_HOLDING = 0x03;
	constexpr uint8_t FN_READ_INPUT = 0x04;
	constexpr uint8_t FN_WRITE_SINGLE = 0x06;
	constexpr uint8_t FN_WRITE_MULTIPLE = 0x10;

	constexpr uint8_t EX_ILLEGAL_FUNCTION = 0x01;
	constexpr uint8_t EX_ILLEGAL_DATA_ADDRESS = 0x02;
	constexpr uint8_t EX_ILLEGAL_DATA_VALUE = 0x03;

	struct ClientSlot
	{
		NetworkClient socket;
		uint8_t buffer[MAX_ADU];
		size_t length = 0;
		uint32_t lastActivity = 0;
		bool inUse = false;
	};

	NetworkServer server(MODBUS_TCP_PORT);
	ClientSlot clients[MODBUS_TCP_MAX_CLIENTS];
	bool serverRunning = false;

	// The input registers, rebuilt from a fresh snapshot for each read request
	uint16_t input[modbustcp::IR_END];

	uint16_t be16(const uint8_t* p) { return static_cast<uint16_t>((p[0] << 8) | p[1]); }

	uint16_t capU16(uint32_t v) { return v > 0xFFFF ? 0xFFFF : static_cast<uint16_t>(v); }
	uint16_t tenthsOfSeconds(uint32_t ms) { return ms == UINT32_MAX ? 0xFFFF : capU16(ms / 100); }

	void put32(uint16_t at, uint32_t v)
	{
		input[at] = static_cast<uint16_t>(v >> 16);
		input[at + 1] = static_cast<uint16_t>(v & 0xFFFF);
	}

	void putFrame(uint16_t at, const CanFrame& f, uint16_t flags)
	{
		put32(at, f.id);
		input[at + 2] = static_cast<uint16_t>((f.len << 8) | (f.extended ? 1 : 0) | flags);
		for (uint8_t i = 0; i < 4; i++) input[at + 3 + i] = static_cast<uint16_t>((f.data[i * 2] << 8) | f.data[i * 2 + 1]);
	}

	void buildInputRegisters()
	{
		using namespace modbustcp;
		memset(input, 0, sizeof(input));
		const battery::Snapshot s = battery::snapshot();
		const AntBms::Status& st = s.status;
		const bool fresh = s.haveStatus && s.statusAgeMs <= static_cast<uint32_t>(settings::value(S_BMS_STALE_MS));
		const int32_t chargeCurrent = settings::value(S_CURRENT_SIGN) ? st.currentDeciAmps : -st.currentDeciAmps;

		// ---- BMS ------------------------------------------------------------------------------
		input[IR_BMS + 0] = 1;									// Map version
		input[IR_BMS + 1] = fresh ? 1 : 0;
		input[IR_BMS + 2] = s.haveStatus ? capU16(s.statusAgeMs / 1000) : 0xFFFF;
		input[IR_BMS + 3] = s.testBattery ? 1 : 0;
		if (s.haveStatus)
		{
			int32_t power = st.powerWatts < 0 ? -st.powerWatts : st.powerWatts;
			if (chargeCurrent < 0) power = -power;
			input[IR_BMS + 4] = st.totalVoltageDeciVolts;
			input[IR_BMS + 5] = static_cast<uint16_t>(static_cast<int16_t>(chargeCurrent));
			input[IR_BMS + 6] = static_cast<uint16_t>(static_cast<int16_t>(power > 32767 ? 32767 : power < -32768 ? -32768 : power));
			input[IR_BMS + 7] = st.soc;
			input[IR_BMS + 8] = capU16(st.capacityRemainingMicroAmpHours / 100000);
			input[IR_BMS + 9] = capU16(st.totalCapacityMicroAmpHours / 100000);
			put32(IR_BMS + 10, st.cycleCapacityMilliAmpHours / 1000);
			put32(IR_BMS + 12, st.uptimeSeconds);
			for (uint8_t i = 0; i < AntBms::TEMPERATURE_SENSORS; i++) input[IR_BMS + 14 + i] = static_cast<uint16_t>(st.temperatures[i]);
			input[IR_BMS + 20] = st.chargeMosfetStatus;
			input[IR_BMS + 21] = st.dischargeMosfetStatus;
			input[IR_BMS + 22] = st.balancerStatus;
			input[IR_BMS + 23] = st.maxCellMillivolts;
			input[IR_BMS + 24] = st.cellWithHighestVoltage;
			input[IR_BMS + 25] = st.minCellMillivolts;
			input[IR_BMS + 26] = st.cellWithLowestVoltage;
			input[IR_BMS + 27] = st.maxCellMillivolts > st.minCellMillivolts ? st.maxCellMillivolts - st.minCellMillivolts : 0;
			input[IR_BMS + 28] = st.averageCellMillivolts;
			input[IR_BMS + 29] = st.cells;
			for (uint8_t i = 0; i < st.cells && i < AntBms::MAX_CELLS; i++) input[IR_CELLS + i] = st.cellMillivolts[i];
		}

		// ---- CAN ------------------------------------------------------------------------------
		const battery::Counters& c = s.counters;
		input[IR_CAN + 0] = static_cast<uint16_t>(s.inverter);
		input[IR_CAN + 1] = s.kbps;
		input[IR_CAN + 2] = s.extendedIds ? 1 : 0;
		input[IR_CAN + 3] = static_cast<uint16_t>(s.tx);
		input[IR_CAN + 4] = s.lastSent;
		input[IR_CAN + 5] = s.lastTotal;
		input[IR_CAN + 6] = tenthsOfSeconds(s.lastCycleAgeMs);
		input[IR_CAN + 7] = tenthsOfSeconds(s.inverterAgeMs);
		input[IR_CAN + 8] = static_cast<uint16_t>(s.sentCurrentDeciAmps);
		input[IR_CAN + 9] = static_cast<uint16_t>(s.sentTemperatureDeciC);
		input[IR_CAN + 10] = s.chargeAllowed ? 1 : 0;
		input[IR_CAN + 11] = s.dischargeAllowed ? 1 : 0;
		input[IR_CAN + 12] = s.chargeWatts;
		input[IR_CAN + 13] = s.dischargeWatts;
		input[IR_CAN + 14] = s.modules;
		input[IR_CAN + 15] = s.tec;
		input[IR_CAN + 16] = s.rec;
		input[IR_CAN + 17] = s.eflg;
		put32(IR_CAN + 18, c.canCyclesOk);
		put32(IR_CAN + 20, c.canCyclesFailed);
		put32(IR_CAN + 22, c.canFramesSent);
		put32(IR_CAN + 24, c.canFramesFailed);
		put32(IR_CAN + 26, c.canCyclesSkippedStale);
		put32(IR_CAN + 28, c.canReinitialisations);
		put32(IR_CAN + 30, c.inverterFrames);
		put32(IR_CAN + 32, c.bmsValidFrames);
		put32(IR_CAN + 34, c.bmsBadChecksum);
		put32(IR_CAN + 36, c.bmsBadCellCount);
		put32(IR_CAN + 38, c.bmsPartialFrames);
		put32(IR_CAN + 40, s.bmsDiscardedBytes);
		input[IR_CAN + 42] = capU16(s.taskLoopMaxMs);
		input[IR_CAN + 43] = settings::value(S_PAUSE_CAN) ? 1 : 0;
		input[IR_CAN + 44] = s.controller;
		input[IR_CAN + 45] = s.listenOnly ? 1 : 0;

		// ---- System ---------------------------------------------------------------------------
		put32(IR_SYSTEM + 0, static_cast<uint32_t>(uptimeMs() / 1000));
		put32(IR_SYSTEM + 2, diag::starts());
		input[IR_SYSTEM + 4] = capU16(diag::crashes());
		input[IR_SYSTEM + 5] = capU16(ESP.getFreeHeap() / 1024);
		input[IR_SYSTEM + 6] = static_cast<uint16_t>(static_cast<int16_t>(WiFi.RSSI()));
		input[IR_SYSTEM + 7] = modbustcp::clientCount();
		{
			// "v3.0.0" -> 300
			unsigned major = 0, minor = 0, patch = 0;
			sscanf(FW_VERSION, "v%u.%u.%u", &major, &minor, &patch);
			input[IR_SYSTEM + 8] = static_cast<uint16_t>(major * 100 + minor * 10 + patch);
		}

		// ---- Frames ---------------------------------------------------------------------------
		battery::FrameRecord tx[8];
		const uint8_t txCount = battery::lastCycle(tx, 8);
		for (uint8_t i = 0; i < txCount; i++) putFrame(IR_TX_FRAMES + i * 8, tx[i].frame, tx[i].ok ? 2 : 0);

		battery::RxSummary rx[24];
		const uint8_t rxCount = battery::received(rx, 24);
		input[IR_RX_COUNT] = rxCount;
		for (uint8_t i = 0; i < rxCount; i++)
		{
			const uint16_t at = IR_RX_FRAMES + i * 10;
			put32(at, rx[i].frame.id);
			input[at + 2] = static_cast<uint16_t>((rx[i].frame.len << 8) | (rx[i].frame.extended ? 1 : 0));
			put32(at + 3, rx[i].count);
			input[at + 5] = tenthsOfSeconds(rx[i].ageMs);
			for (uint8_t b = 0; b < 4; b++) input[at + 6 + b] = static_cast<uint16_t>((rx[i].frame.data[b * 2] << 8) | rx[i].frame.data[b * 2 + 1]);
		}
	}

	// ---- Holding registers: the settings ------------------------------------------------------
	bool readHolding(uint16_t address, uint16_t& out)
	{
		if (address < SETTING_COUNT)
		{
			// Settings that can be negative are signed 16-bit; the rest unsigned (e.g. 60000 ms)
			const int32_t v = settings::value(static_cast<Setting>(address));
			out = static_cast<uint16_t>(v);
			return true;
		}
		if (address == modbustcp::HR_RESET_COUNTERS)
		{
			out = 0;
			return true;
		}
		return false;
	}

	// Checks a write without making it: 0 = fine, else the exception code
	uint8_t checkWrite(uint16_t address, uint16_t raw, int32_t& value)
	{
		if (address == modbustcp::HR_RESET_COUNTERS)
		{
			value = raw;
			return raw == 1 ? 0 : EX_ILLEGAL_DATA_VALUE;
		}
		if (address >= SETTING_COUNT) return EX_ILLEGAL_DATA_ADDRESS;
		const Setting s = static_cast<Setting>(address);
		value = settings::info(s).min < 0 ? static_cast<int16_t>(raw) : raw;
		return settings::valid(s, value) ? 0 : EX_ILLEGAL_DATA_VALUE;
	}

	void applyWrite(uint16_t address, int32_t value)
	{
		if (address == modbustcp::HR_RESET_COUNTERS)
		{
			battery::resetCounters();
			LOGF("Counters reset over Modbus");
			return;
		}
		settings::set(static_cast<Setting>(address), value, "modbus");
	}

	// ---- Framing (AlphaRTU2TCP) ---------------------------------------------------------------
	void sendPdu(ClientSlot& c, const uint8_t* header, const uint8_t* pdu, size_t pduLength)
	{
		uint8_t out[MAX_ADU];
		memcpy(out, header, 4);										// transaction + protocol id echoed
		const uint16_t length = static_cast<uint16_t>(pduLength + 1);	// unit id + PDU
		out[4] = static_cast<uint8_t>(length >> 8);
		out[5] = static_cast<uint8_t>(length & 0xFF);
		out[6] = header[6];											// unit id echoed
		memcpy(&out[MBAP_HEADER], pdu, pduLength);
		c.socket.write(out, MBAP_HEADER + pduLength);
	}

	void sendException(ClientSlot& c, const uint8_t* header, uint8_t function, uint8_t code)
	{
		const uint8_t pdu[] = { static_cast<uint8_t>(function | 0x80), code };
		sendPdu(c, header, pdu, sizeof(pdu));
	}

	void handleRequest(ClientSlot& c, const uint8_t* adu, size_t pduLength)
	{
		const uint8_t* header = adu;
		const uint8_t* pdu = adu + MBAP_HEADER;
		const uint8_t function = pdu[0];

		switch (function)
		{
		case FN_READ_HOLDING:
		case FN_READ_INPUT:
		{
			if (pduLength != 5) { sendException(c, header, function, EX_ILLEGAL_DATA_VALUE); return; }
			const uint16_t start = be16(&pdu[1]);
			const uint16_t count = be16(&pdu[3]);
			if (count < 1 || count > 125) { sendException(c, header, function, EX_ILLEGAL_DATA_VALUE); return; }
			uint8_t out[2 + 250];
			size_t n = 0;
			out[n++] = function;
			out[n++] = static_cast<uint8_t>(count * 2);
			if (function == FN_READ_INPUT)
			{
				if (static_cast<uint32_t>(start) + count > modbustcp::IR_END) { sendException(c, header, function, EX_ILLEGAL_DATA_ADDRESS); return; }
				buildInputRegisters();
				for (uint16_t i = 0; i < count; i++)
				{
					out[n++] = static_cast<uint8_t>(input[start + i] >> 8);
					out[n++] = static_cast<uint8_t>(input[start + i] & 0xFF);
				}
			}
			else
			{
				for (uint16_t i = 0; i < count; i++)
				{
					uint16_t v;
					if (!readHolding(static_cast<uint16_t>(start + i), v)) { sendException(c, header, function, EX_ILLEGAL_DATA_ADDRESS); return; }
					out[n++] = static_cast<uint8_t>(v >> 8);
					out[n++] = static_cast<uint8_t>(v & 0xFF);
				}
			}
			sendPdu(c, header, out, n);
			break;
		}
		case FN_WRITE_SINGLE:
		{
			if (!settings::value(S_MODBUS_WRITES)) { sendException(c, header, function, EX_ILLEGAL_FUNCTION); return; }
			if (pduLength != 5) { sendException(c, header, function, EX_ILLEGAL_DATA_VALUE); return; }
			const uint16_t address = be16(&pdu[1]);
			int32_t value;
			const uint8_t ex = checkWrite(address, be16(&pdu[3]), value);
			if (ex) { sendException(c, header, function, ex); return; }
			applyWrite(address, value);
			sendPdu(c, header, pdu, 5);		// Success echoes the request
			break;
		}
		case FN_WRITE_MULTIPLE:
		{
			if (!settings::value(S_MODBUS_WRITES)) { sendException(c, header, function, EX_ILLEGAL_FUNCTION); return; }
			const uint16_t start = be16(&pdu[1]);
			const uint16_t count = pduLength >= 6 ? be16(&pdu[3]) : 0;
			const uint8_t byteCount = pduLength >= 6 ? pdu[5] : 0;
			if (count < 1 || count > 123 || byteCount != count * 2 || pduLength != 6u + byteCount)
			{
				sendException(c, header, function, EX_ILLEGAL_DATA_VALUE);
				return;
			}
			// All or nothing: check every value before changing any
			int32_t values[123];
			for (uint16_t i = 0; i < count; i++)
			{
				const uint8_t ex = checkWrite(static_cast<uint16_t>(start + i), be16(&pdu[6 + i * 2]), values[i]);
				if (ex) { sendException(c, header, function, ex); return; }
			}
			for (uint16_t i = 0; i < count; i++) applyWrite(static_cast<uint16_t>(start + i), values[i]);
			sendPdu(c, header, pdu, 5);		// fn, start, quantity
			break;
		}
		default:
			sendException(c, header, function, EX_ILLEGAL_FUNCTION);
			break;
		}
	}

	void serviceClient(ClientSlot& c, uint32_t now)
	{
		if (!c.socket.connected() || now - c.lastActivity >= CLIENT_IDLE_TIMEOUT_MS)
		{
			c.socket.stop();
			c.inUse = false;
			return;
		}
		while (c.socket.available() && c.length < sizeof(c.buffer))
		{
			const int got = c.socket.read(c.buffer + c.length, sizeof(c.buffer) - c.length);
			if (got <= 0) break;
			c.length += got;
			c.lastActivity = now;
		}
		if (c.length < MBAP_HEADER)
		{
			return;
		}
		const uint16_t protocol = be16(&c.buffer[2]);
		const uint16_t length = be16(&c.buffer[4]);		// unit id + PDU
		if (protocol != 0 || length < 2 || length > MAX_PDU + 1)
		{
			LOGF("Modbus TCP: malformed header, closing connection");
			c.socket.stop();
			c.inUse = false;
			return;
		}
		const size_t frameLength = 6 + length;
		if (c.length < frameLength)
		{
			return;
		}
		// One request per client per pass of the main loop keeps the panel and OTA responsive.
		handleRequest(c, c.buffer, length - 1);
		memmove(c.buffer, c.buffer + frameLength, c.length - frameLength);
		c.length -= frameLength;
	}

	void acceptClients(uint32_t now)
	{
		NetworkClient incoming = server.accept();
		if (!incoming)
		{
			return;
		}
		for (ClientSlot& c : clients)
		{
			if (!c.inUse)
			{
				c.socket = incoming;
				c.socket.setNoDelay(true);
				c.length = 0;
				c.lastActivity = now;
				c.inUse = true;
				LOGF("Modbus TCP: client %s connected", incoming.remoteIP().toString().c_str());
				return;
			}
		}
		LOGF("Modbus TCP: refusing client, %u already connected", MODBUS_TCP_MAX_CLIENTS);
		incoming.stop();
	}
}

namespace modbustcp
{
	void begin()
	{
		if (!ENABLE_MODBUS_TCP)
		{
			return;
		}
		server.begin();
		server.setNoDelay(true);
		serverRunning = true;
		LOGF("Modbus TCP: listening on port %u", MODBUS_TCP_PORT);
	}

	void loop()
	{
		if (!serverRunning || WiFi.status() != WL_CONNECTED)
		{
			return;
		}
		const uint32_t now = millis();
		acceptClients(now);
		for (ClientSlot& c : clients)
		{
			if (c.inUse)
			{
				serviceClient(c, now);
			}
		}
	}

	uint8_t clientCount()
	{
		uint8_t n = 0;
		for (const ClientSlot& c : clients)
		{
			n += c.inUse ? 1 : 0;
		}
		return n;
	}
}
