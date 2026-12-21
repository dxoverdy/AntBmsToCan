/*
Stubs.cpp - simulator-only stand-ins for the modules the real Ui.cpp calls.  The battery is the
frame captured from the real 22S LTO pack, run through the real decoder and the real CAN encoders
for whichever inverter the Inverter setting picks, and the inverter answers as each one does.
Nothing here talks to hardware or the network.
*/
#include <deque>

#include "Sim.h"
#include "Battery.h"
#include "Display.h"
#include "LithiumCan.h"
#include "ModbusTcp.h"
#include "Net.h"
#include "NetLog.h"
#include "PylonCan.h"
#include "TestBattery.h"

SerialShim Serial;
EspShim ESP;
WiFiShim WiFi;

namespace sim
{
	uint32_t nowMs = 0;
	uint8_t shown[W * H] = {};
	bool captureBusy = false;
	std::deque<KeyEvent> keys;
	uint32_t startMs = 0;

	void pushKey(Key key, bool repeat, uint32_t heldMs) { keys.push_back({ key, repeat, heldMs }); }
	void setStart(uint32_t ms) { startMs = ms; }
	time_t epochNow() { return 1797604325 + static_cast<time_t>((nowMs - startMs) / 1000); }
}

void logPrintf(const char* fmt, ...)
{
	(void)fmt;		// Quiet: the panel's log lines aren't wanted in the tour output
}

namespace diag
{
	uint32_t starts() { return 14; }
	uint32_t powerLosses() { return 11; }
	uint32_t brownouts() { return 0; }
	uint32_t crashes() { return 0; }
}

// ---------------------------------------------------------------------------------------------
// Display and buttons
// ---------------------------------------------------------------------------------------------
namespace
{
	Adafruit_SH1106G oled;
	bool isAwake = true;
}

namespace display
{
	void begin() {}
	bool present() { return true; }
	Adafruit_SH1106G& gfx() { return oled; }
	void show() { if (isAwake) oled.display(); }
	void setAwake(bool awake) { isAwake = awake; }
	bool awake() { return isAwake; }
	void showOta(const char*, int) {}
}

namespace buttons
{
	void begin() {}
	bool next(KeyEvent& e)
	{
		if (sim::keys.empty()) return false;
		e = sim::keys.front();
		sim::keys.pop_front();
		return true;
	}
	void inject(Key key) { sim::pushKey(key, false, 0); }
	const char* name(Key) { return "KEY"; }
}

// ---------------------------------------------------------------------------------------------
// The battery task
// ---------------------------------------------------------------------------------------------
namespace
{
	AntBms::Status status()
	{
		uint8_t frame[AntBms::FRAME_LENGTH];
		memcpy(frame, TestBattery::CAPTURED_FRAME, sizeof(frame));
		if (settings::value(S_TEST_BATTERY))
		{
			TestBattery::Params p;
			p.cells = static_cast<uint8_t>(settings::value(S_CELLS));
			p.cellMillivolts = static_cast<uint16_t>(settings::value(S_TEST_CELL_MV));
			p.spreadMillivolts = static_cast<uint16_t>(settings::value(S_TEST_SPREAD_MV));
			p.soc = static_cast<uint8_t>(settings::value(S_TEST_SOC));
			p.currentDeciAmps = static_cast<int16_t>(settings::value(S_TEST_CURRENT));
			p.antCurrentPositiveIsCharge = settings::value(S_CURRENT_SIGN) != 0;
			p.temperatureC = static_cast<int8_t>(settings::value(S_TEST_TEMP));
			p.chargeMosfetOn = settings::value(S_TEST_CHG_MOS) != 0;
			p.dischargeMosfetOn = settings::value(S_TEST_DIS_MOS) != 0;
			p.uptimeSeconds = 1234;
			TestBattery::buildFrame(p, frame);
		}
		AntBms::Status s = {};
		AntBms::decode(frame, 0, s);
		return s;
	}

	InverterMode mode() { return static_cast<InverterMode>(settings::value(S_INVERTER)); }

	uint8_t buildCycle(const AntBms::Status& st, battery::FrameRecord* out, LithiumCan::Summary& sum)
	{
		if (mode() == InverterMode::me3000Pylon)
		{
			const PylonCan::Settings ps = { settings::value(S_CAN_PROFILE) ? PylonCan::Profile::PylonSpec : PylonCan::Profile::Legacy,
											static_cast<uint8_t>(settings::value(S_CELLS)), static_cast<uint16_t>(settings::value(S_CVL)),
											static_cast<uint16_t>(settings::value(S_DVL)), static_cast<int16_t>(settings::value(S_CCL)),
											static_cast<int16_t>(settings::value(S_DCL)), settings::value(S_CURRENT_SIGN) != 0,
											settings::value(S_FLAGS_FROM_BMS) != 0, static_cast<uint16_t>(settings::value(S_SOH)) };
			PylonCan::Frame pf[PylonCan::FRAME_COUNT];
			const size_t n = PylonCan::buildFrames(st, ps, pf);
			for (size_t i = 0; i < n; i++)
			{
				out[i].frame = { pf[i].id, false, pf[i].len, {} };
				memcpy(out[i].frame.data, pf[i].data, 8);
				out[i].ok = true;
			}
			sum = { true, true, 0, 0, 0, false, false };
			return static_cast<uint8_t>(n);
		}
		const LithiumCan::Settings ls = { mode() == InverterMode::smile5 ? LithiumCan::Variant::Smile5 : LithiumCan::Variant::SofarGeneralLithium,
										  static_cast<uint8_t>(settings::value(S_CELLS)), static_cast<uint16_t>(settings::value(S_CVL)),
										  static_cast<uint16_t>(settings::value(S_DVL)), static_cast<int16_t>(settings::value(S_CCL)),
										  static_cast<int16_t>(settings::value(S_DCL)), settings::value(S_CURRENT_SIGN) != 0,
										  settings::value(S_FLAGS_FROM_BMS) != 0, static_cast<uint8_t>(settings::value(S_TYPE_CODE)),
										  static_cast<uint8_t>(settings::value(S_MODULES)), settings::value(S_ANNOUNCE) != 0,
										  settings::value(S_EXTRA_FRAMES) != 0, settings::value(S_S5_STATUS_FRAME) != 0,
										  static_cast<uint8_t>(settings::value(S_S5_STATUS_VALUE)), false };
		LithiumCan::Guard guard;
		CanFrame f[LithiumCan::MAX_FRAMES];
		const size_t n = LithiumCan::buildFrames(st, ls, guard, f, &sum);
		for (size_t i = 0; i < n; i++) out[i] = { f[i], true };
		return static_cast<uint8_t>(n);
	}

	// Time since the last whole second (frames go out on the second, the inverter answers 40ms later)
	uint32_t sinceTx() { return sim::nowMs % 1000; }
	uint32_t sinceRx() { return (sim::nowMs + 960) % 1000; }
}

namespace battery
{
	void begin(bool) {}
	void mainLoopAlive() {}

	Snapshot snapshot()
	{
		Snapshot s = {};
		s.haveStatus = true;
		s.status = status();
		s.statusAgeMs = 412;
		s.testBattery = settings::value(S_TEST_BATTERY) != 0;
		s.inverter = mode();
		s.kbps = mode() == InverterMode::me3000GeneralLithium ? 250 : 500;
		s.extendedIds = mode() != InverterMode::me3000Pylon;
		s.controller = 1;		// ESP32 TWAI: the v3 board (SN65HVD230)
		s.tx = settings::value(S_PAUSE_CAN) ? TxState::paused : TxState::sending;
		FrameRecord f[8];
		LithiumCan::Summary sum = {};
		s.lastTotal = s.lastSent = buildCycle(s.status, f, sum);
		s.lastCycleAgeMs = sinceTx();
		s.inverterAgeMs = sinceRx();
		s.sentCurrentDeciAmps = static_cast<int16_t>(settings::value(S_CURRENT_SIGN) ? s.status.currentDeciAmps : -s.status.currentDeciAmps);
		s.chargeAllowed = sum.chargeAllowed;
		s.dischargeAllowed = sum.dischargeAllowed;
		s.chargeWatts = sum.chargePowerWatts;
		s.dischargeWatts = sum.dischargePowerWatts;
		s.modules = sum.modules;
		s.counters.bmsValidFrames = 273611;
		s.counters.bmsBadChecksum = 3;
		s.counters.bmsPartialFrames = 12;
		s.counters.canCyclesOk = 273598;
		s.counters.canFramesSent = 273598 * s.lastTotal;
		s.counters.inverterFrames = 547201;
		s.bmsDiscardedBytes = 870;
		s.taskLoopMaxMs = 4;
		return s;
	}

	uint8_t lastCycle(FrameRecord* out, uint8_t max)
	{
		FrameRecord f[8];
		LithiumCan::Summary sum;
		const uint8_t n = buildCycle(status(), f, sum);
		for (uint8_t i = 0; i < n && i < max; i++) out[i] = f[i];
		return n < max ? n : max;
	}

	uint8_t received(RxSummary* out, uint8_t max)
	{
		uint8_t n = 0;
		auto add = [&](uint32_t id, bool ext, std::initializer_list<uint8_t> data, uint32_t count) {
			if (n >= max) return;
			RxSummary r = {};
			r.frame.id = id;
			r.frame.extended = ext;
			r.frame.len = 8;
			uint8_t i = 0;
			for (uint8_t b : data) r.frame.data[i++] = b;
			r.count = count;
			r.ageMs = sinceRx();
			out[n++] = r;
		};
		switch (mode())
		{
		case InverterMode::me3000Pylon:
			add(0x305, false, { 0, 0, 0, 0, 0, 0, 0, 0 }, 273600);
			add(0x71F, false, { 0, 0, 0, 0, 0, 0, 0, 0 }, 273600);
			break;
		case InverterMode::me3000GeneralLithium:
			add(0x0CF200A0, true, { 0xFF, 0x05, 0x02, 0x00, 0x01, 0x03, 0x01, 0x04 }, 1846);
			break;
		case InverterMode::smile5:
			add(0x0CF200A0, true, { 0xFF, 0x05, 0x02, 0x00, 0x01, 0x03, 0x01, 0x04 }, 1846);
			add(0x0CF200C0, true, { 0x00, 0xAA, 0x00, 0x00, 0x00, 0x00, 0x1E, 0x00 }, 3);
			break;
		}
		return n;
	}

	void resetCounters() {}
	uint32_t lastTxMs() { return sim::nowMs - sinceTx(); }
	uint32_t lastRxMs() { return sim::nowMs - sinceRx(); }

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
		return m == InverterMode::smile5 ? "SMILE5" : m == InverterMode::me3000GeneralLithium ? "ME3000SP General Lithium" : "ME3000SP Pylon";
	}
}

// ---------------------------------------------------------------------------------------------
// Network
// ---------------------------------------------------------------------------------------------
namespace modbustcp
{
	void begin() {}
	void loop() {}
	uint8_t clientCount() { return 1; }
}

namespace net
{
	void begin() {}
	void loop() {}
	void serviceOta() {}
	bool wifiConnected() { return true; }
	bool otaInProgress() { return false; }
	const char* hostname() { return settings::get().deviceName; }
	const char* ssid() { return "HomeNet"; }
	const char* builtInSsid() { return "HomeNet"; }
	bool onBuiltIn() { return true; }
	bool hasSaved() { return false; }
	uint8_t scan(Network* out, uint8_t max)
	{
		const Network found[] = { { "HomeNet", -52, false }, { "Garage", -67, false }, { "Neighbours", -81, false } };
		uint8_t n = 0;
		for (const Network& f : found) if (n < max) out[n++] = f;
		return n;
	}
	void join(const char*, const char*, const char*) {}
	Join joinState() { return Join::none; }
	uint32_t joinSeconds() { return 0; }
	const char* joinSsid() { return ""; }
	void forget() {}
}
