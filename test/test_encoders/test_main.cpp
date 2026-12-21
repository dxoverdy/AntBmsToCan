/*
Unit tests for what goes on the wire, run on the computer:  pio test -e native

	- the ANT BMS decoder, on the frame captured from the live 22S LTO system
	- PylonCan: the ME3000SP frames must stay byte-for-byte what AntBmsToCan has always sent
	  (the LEGACY bytes in the README); PYLON_SPEC as documented
	- LithiumCan: the 29-bit General Lithium / SMILE5 frames, field by field, and the voltage cut-offs
	- TestBattery: its frames pass the real decoder and carry the values asked for
*/
#include <unity.h>
#include <string.h>
#include <initializer_list>

#include "../../src/AntBms.cpp"
#include "../../src/PylonCan.cpp"
#include "../../src/LithiumCan.cpp"
#include "../../src/TestBattery.cpp"

static AntBms::Status captured()
{
	AntBms::Status s;
	TEST_ASSERT_EQUAL(static_cast<int>(AntBms::FrameResult::Ok), static_cast<int>(AntBms::decode(TestBattery::CAPTURED_FRAME, 22, s)));
	return s;
}

static void assertFrame(const uint8_t* expected, const uint8_t* actual, uint8_t len)
{
	TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, actual, len);
}

// ---- ANT BMS -------------------------------------------------------------------------------

void test_decode_captured_frame()
{
	const AntBms::Status s = captured();
	TEST_ASSERT_EQUAL_UINT16(560, s.totalVoltageDeciVolts);
	TEST_ASSERT_EQUAL_INT32(43, s.currentDeciAmps);
	TEST_ASSERT_EQUAL_UINT8(99, s.soc);
	TEST_ASSERT_EQUAL_UINT8(22, s.cells);
	TEST_ASSERT_EQUAL_UINT16(2573, s.maxCellMillivolts);
	TEST_ASSERT_EQUAL_UINT8(18, s.cellWithHighestVoltage);
	TEST_ASSERT_EQUAL_UINT16(2500, s.minCellMillivolts);
	TEST_ASSERT_EQUAL_UINT8(7, s.cellWithLowestVoltage);
	TEST_ASSERT_EQUAL_UINT32(120000000UL, s.totalCapacityMicroAmpHours);
	TEST_ASSERT_EQUAL_INT16(20, s.temperatures[AntBms::TEMPERATURE_MOSFET]);
	TEST_ASSERT_EQUAL_INT16(17, s.temperatures[AntBms::TEMPERATURE_SENSOR_1]);
	TEST_ASSERT_EQUAL_INT16(18, s.temperatures[AntBms::TEMPERATURE_SENSOR_4]);
}

void test_decode_rejects_wrong_cell_count_and_checksum()
{
	AntBms::Status s;
	TEST_ASSERT_EQUAL(static_cast<int>(AntBms::FrameResult::BadCellCount), static_cast<int>(AntBms::decode(TestBattery::CAPTURED_FRAME, 16, s)));
	uint8_t frame[AntBms::FRAME_LENGTH];
	memcpy(frame, TestBattery::CAPTURED_FRAME, sizeof(frame));
	frame[10] ^= 0x01;
	TEST_ASSERT_EQUAL(static_cast<int>(AntBms::FrameResult::BadChecksum), static_cast<int>(AntBms::decode(frame, 22, s)));
}

void test_parser_finds_frame_after_noise()
{
	AntBms::FrameParser parser;
	// Line noise and a false start.  (The parser doesn't backtrack inside a false header, so noise
	// ending in AA 55 would cost that frame; the line is quiet between real frames, so it doesn't arise.)
	const uint8_t noise[] = { 0x00, 0xAA, 0x12, 0xAA, 0x55, 0xAA, 0x00, 0x5A };
	for (uint8_t b : noise) TEST_ASSERT_FALSE(parser.feed(b));
	bool complete = false;
	for (size_t i = 0; i < AntBms::FRAME_LENGTH; i++) complete = parser.feed(TestBattery::CAPTURED_FRAME[i]);
	TEST_ASSERT_TRUE(complete);
	TEST_ASSERT_EQUAL_HEX8_ARRAY(TestBattery::CAPTURED_FRAME, parser.frame(), AntBms::FRAME_LENGTH);
}

// ---- PylonCan: ME3000SP --------------------------------------------------------------------

static PylonCan::Settings pylonSettings(PylonCan::Profile profile)
{
	return { profile, 22, 2618, 1950, 400, 400, false, false, 100 };
}

void test_pylon_legacy_is_unchanged()
{
	// The LEGACY bytes in the README, from the same captured frame
	PylonCan::Frame f[PylonCan::FRAME_COUNT];
	TEST_ASSERT_EQUAL(6, PylonCan::buildFrames(captured(), pylonSettings(PylonCan::Profile::Legacy), f));

	const uint32_t ids[6] = { 0x351, 0x355, 0x356, 0x359, 0x35C, 0x35E };
	const uint8_t data[6][8] = {
		{ 0x3F, 0x02, 0x90, 0x01, 0x90, 0x01, 0xAD, 0x01 },
		{ 0x63, 0x00, 0x64, 0x00, 0xDE, 0x03, 0x00, 0x00 },
		{ 0xE0, 0x15, 0xD5, 0xFF, 0xC8, 0x00, 0x00, 0x00 },
		{ 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
		{ 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
		{ 'P', 'Y', 'L', 'O', 'Y', 'L', 'O', 'N' },
	};
	for (int i = 0; i < 6; i++)
	{
		TEST_ASSERT_EQUAL_HEX32(ids[i], f[i].id);
		TEST_ASSERT_EQUAL_UINT8(8, f[i].len);
		assertFrame(data[i], f[i].data, 8);
	}
}

void test_pylon_spec()
{
	PylonCan::Frame f[PylonCan::FRAME_COUNT];
	PylonCan::buildFrames(captured(), pylonSettings(PylonCan::Profile::PylonSpec), f);
	const uint8_t v356[6] = { 0xE0, 0x15, 0xD5, 0xFF, 0xB4, 0x00 };		// Hottest cell sensor, 18.0 C
	const uint8_t v359[7] = { 0, 0, 0, 0, 1, 'P', 'N' };
	const uint8_t v35C[2] = { 0xC0, 0x00 };
	TEST_ASSERT_EQUAL_UINT8(6, f[2].len);
	assertFrame(v356, f[2].data, 6);
	TEST_ASSERT_EQUAL_UINT8(7, f[3].len);
	assertFrame(v359, f[3].data, 7);
	TEST_ASSERT_EQUAL_UINT8(2, f[4].len);
	assertFrame(v35C, f[4].data, 2);
	TEST_ASSERT_EQUAL_MEMORY("PYLON   ", f[5].data, 8);
}

// ---- LithiumCan: 29-bit ----------------------------------------------------------------------

static LithiumCan::Settings lithiumSettings(LithiumCan::Variant variant)
{
	return { variant, 22, 2618, 1950, 400, 400, false, false, 24, 0, true, true, false, 0, false };
}

void test_lithium_general_lithium_frames()
{
	CanFrame f[LithiumCan::MAX_FRAMES];
	LithiumCan::Guard guard;
	LithiumCan::Summary summary;
	const size_t n = LithiumCan::buildFrames(captured(), lithiumSettings(LithiumCan::Variant::SofarGeneralLithium), guard, f, &summary);
	TEST_ASSERT_EQUAL(4, n);		// Only the four the SOFAR reads; it sends 0x0CF200A0 itself
	for (size_t i = 0; i < n; i++)
	{
		TEST_ASSERT_TRUE(f[i].extended);
		TEST_ASSERT_EQUAL_UINT8(8, f[i].len);
	}

	// Main: SOC 99% -> 248, 56.0 V -> 2800 (0.02 V), -4.3 A + 32000 -> 31957, type 24
	TEST_ASSERT_EQUAL_HEX32(0x18F212F3, f[0].id);
	const uint8_t main[8] = { 0xF8, 0x0A, 0xF0, 0x7C, 0xD5, 0x00, 0x00, 0x18 };
	assertFrame(main, f[0].data, 8);

	// Limits: both allowed, 40 A x 56.0 V = 2240 W each way, 120 Ah -> 2 modules
	TEST_ASSERT_EQUAL_HEX32(0x0CF100C0, f[1].id);
	const uint8_t limits[8] = { 0x50, 0x08, 0xC0, 0x08, 0xC0, 0x00, 0x02, 0x00 };
	assertFrame(limits, f[1].data, 8);

	// Temperatures: lowest 17 C sensor 1, highest 18 C sensor 3, as C + 40
	TEST_ASSERT_EQUAL_HEX32(0x181F17F3, f[2].id);
	const uint8_t temps[8] = { 0x01, 0x39, 0x01, 0x01, 0x3A, 0x03, 0x00, 0x00 };
	assertFrame(temps, f[2].data, 8);

	TEST_ASSERT_EQUAL_HEX32(0x18F214F3, f[3].id);
	const uint8_t zero[8] = {};
	assertFrame(zero, f[3].data, 8);

	TEST_ASSERT_TRUE(summary.chargeAllowed);
	TEST_ASSERT_EQUAL_UINT16(2240, summary.chargePowerWatts);
}

void test_lithium_power_limit_round_trips_through_the_inverter_sum()
{
	// SOFAR: current (0.01 A) = watts * 1000 / CAPREF, CAPREF = d1..2 / 5.  Must not exceed the limit.
	CanFrame f[LithiumCan::MAX_FRAMES];
	LithiumCan::Guard guard;
	LithiumCan::buildFrames(captured(), lithiumSettings(LithiumCan::Variant::SofarGeneralLithium), guard, f);
	const uint32_t capref = ((f[0].data[1] << 8) | f[0].data[2]) / 5;
	const uint32_t watts = (f[1].data[3] << 8) | f[1].data[4];
	const uint32_t centiAmps = watts * 1000 / capref;
	TEST_ASSERT_TRUE(centiAmps <= 4000);
	TEST_ASSERT_TRUE(centiAmps >= 3990);
}

void test_lithium_smile5_extras()
{
	CanFrame f[LithiumCan::MAX_FRAMES];
	LithiumCan::Guard guard;
	const size_t n = LithiumCan::buildFrames(captured(), lithiumSettings(LithiumCan::Variant::Smile5), guard, f);
	TEST_ASSERT_EQUAL(7, n);

	TEST_ASSERT_EQUAL_HEX32(0x181E17F3, f[4].id);
	const uint8_t cells[8] = { 0x01, 0x09, 0xC4, 0x07, 0x01, 0x0A, 0x0D, 0x12 };		// 2.500 V cell 7, 2.573 V cell 18
	assertFrame(cells, f[4].data, 8);

	TEST_ASSERT_EQUAL_HEX32(0x18F30001, f[5].id);
	const uint8_t soc[8] = { 0xF8, 0xF8, 0, 0, 0, 0, 0, 0 };		// Two modules
	assertFrame(soc, f[5].data, 8);

	TEST_ASSERT_EQUAL_HEX32(0x0CF200A0, f[6].id);
	assertFrame(LithiumCan::ANNOUNCE_PAYLOAD, f[6].data, 8);
}

void test_lithium_smile5_options_off_and_status_frame()
{
	LithiumCan::Settings s = lithiumSettings(LithiumCan::Variant::Smile5);
	s.smile5Announce = false;
	s.smile5ExtraFrames = false;
	s.smile5StatusFrame = true;
	s.smile5StatusValue = 0x55;
	CanFrame f[LithiumCan::MAX_FRAMES];
	LithiumCan::Guard guard;
	TEST_ASSERT_EQUAL(5, LithiumCan::buildFrames(captured(), s, guard, f));
	TEST_ASSERT_EQUAL_HEX32(0x185717F3, f[4].id);
	TEST_ASSERT_EQUAL_HEX8(0x55, f[4].data[0]);
}

void test_lithium_no_backstop_when_limits_match_the_inverter()
{
	// 22 x 2.618 V = 57.596 V, the inverter's own 57.6 V: the inverter does the taper, we stay out of it
	AntBms::Status st = captured();
	LithiumCan::Settings s = lithiumSettings(LithiumCan::Variant::Smile5);
	LithiumCan::Guard guard;
	CanFrame f[LithiumCan::MAX_FRAMES];
	LithiumCan::Summary sum;
	for (uint16_t v : { 570, 575, 576, 577 })
	{
		st.totalVoltageDeciVolts = v;
		LithiumCan::buildFrames(st, s, guard, f, &sum);
		TEST_ASSERT_TRUE(sum.chargeAllowed);
		TEST_ASSERT_FALSE(sum.chargeBackstopActive);
	}
	// 22 x 1.950 V = 42.9 V is below the SMILE5's own 48.0 V floor (type 24): the inverter stops first
	st.totalVoltageDeciVolts = 429;
	LithiumCan::buildFrames(st, s, guard, f, &sum);
	TEST_ASSERT_TRUE(sum.dischargeAllowed);
	TEST_ASSERT_FALSE(sum.dischargeBackstopActive);
}

void test_lithium_charge_backstop_with_hysteresis()
{
	// A pack that wants less than the inverter's 57.6 V: 22 x 2.500 V = 55.0 V
	AntBms::Status st = captured();
	LithiumCan::Settings s = lithiumSettings(LithiumCan::Variant::Smile5);
	s.chargeVoltageLimitPerCellMillivolts = 2500;
	LithiumCan::Guard guard;
	CanFrame f[LithiumCan::MAX_FRAMES];
	LithiumCan::Summary sum;

	st.totalVoltageDeciVolts = 550;		// Reached: stop charging
	LithiumCan::buildFrames(st, s, guard, f, &sum);
	TEST_ASSERT_TRUE(sum.chargeBackstopActive);
	TEST_ASSERT_FALSE(sum.chargeAllowed);
	TEST_ASSERT_TRUE(sum.dischargeAllowed);
	TEST_ASSERT_EQUAL_HEX8(0x10, f[1].data[0]);
	TEST_ASSERT_EQUAL_HEX8(0x00, f[1].data[3]);
	TEST_ASSERT_EQUAL_HEX8(0x00, f[1].data[4]);

	st.totalVoltageDeciVolts = 548;		// Not 0.3 V below yet: still stopped
	LithiumCan::buildFrames(st, s, guard, f, &sum);
	TEST_ASSERT_FALSE(sum.chargeAllowed);

	st.totalVoltageDeciVolts = 547;		// 0.3 V below: charging again
	LithiumCan::buildFrames(st, s, guard, f, &sum);
	TEST_ASSERT_TRUE(sum.chargeAllowed);

	// Type code 13 makes the inverter's own limit 54.0 V, below 55.0 V: no backstop needed
	s.batteryTypeCode = 13;
	st.totalVoltageDeciVolts = 552;
	LithiumCan::buildFrames(st, s, guard, f, &sum);
	TEST_ASSERT_FALSE(sum.chargeBackstopActive);
	TEST_ASSERT_TRUE(sum.chargeAllowed);
}

void test_lithium_discharge_backstop_and_mosfet_flags()
{
	AntBms::Status st = captured();
	LithiumCan::Settings s = lithiumSettings(LithiumCan::Variant::SofarGeneralLithium);
	LithiumCan::Guard guard;
	CanFrame f[LithiumCan::MAX_FRAMES];
	LithiumCan::Summary sum;

	s.dischargeVoltageLimitPerCellMillivolts = 2100;	// 22 x 2.100 V = 46.2 V, above the SOFAR's 44.5 V floor
	st.totalVoltageDeciVolts = 462;
	LithiumCan::buildFrames(st, s, guard, f, &sum);
	TEST_ASSERT_TRUE(sum.dischargeBackstopActive);
	TEST_ASSERT_FALSE(sum.dischargeAllowed);
	TEST_ASSERT_EQUAL_HEX8(0x40, f[1].data[0]);
	s.dischargeVoltageLimitPerCellMillivolts = 1950;

	st = captured();
	guard = LithiumCan::Guard();
	s.chargeDischargeEnableFromBms = true;
	st.chargeMosfetStatus = 4;			// "Battery full"
	LithiumCan::buildFrames(st, s, guard, f, &sum);
	TEST_ASSERT_FALSE(sum.chargeAllowed);
	TEST_ASSERT_TRUE(sum.dischargeAllowed);
}

void test_lithium_soc_and_modules()
{
	TEST_ASSERT_EQUAL_UINT8(0, LithiumCan::socCounts(0));
	TEST_ASSERT_EQUAL_UINT8(125, LithiumCan::socCounts(50));
	TEST_ASSERT_EQUAL_UINT8(250, LithiumCan::socCounts(100));
	TEST_ASSERT_EQUAL_UINT8(250, LithiumCan::socCounts(120));
	AntBms::Status st = captured();
	LithiumCan::Settings s = lithiumSettings(LithiumCan::Variant::Smile5);
	TEST_ASSERT_EQUAL_UINT8(2, LithiumCan::moduleCount(st, s));
	st.totalCapacityMicroAmpHours = 20000000UL;		// 20 Ah: still at least one
	TEST_ASSERT_EQUAL_UINT8(1, LithiumCan::moduleCount(st, s));
	s.modules = 5;
	TEST_ASSERT_EQUAL_UINT8(5, LithiumCan::moduleCount(st, s));

	// SMILE5 has 6 module slots and reads one byte of 0x18F30001 per module: never more than 6
	s.modules = 9;
	TEST_ASSERT_EQUAL_UINT8(6, LithiumCan::moduleCount(st, s));
	s.modules = 0;
	st.totalCapacityMicroAmpHours = 1000000000UL;		// 1000 Ah
	TEST_ASSERT_EQUAL_UINT8(6, LithiumCan::moduleCount(st, s));
	CanFrame f[LithiumCan::MAX_FRAMES];
	LithiumCan::Guard guard;
	LithiumCan::buildFrames(st, s, guard, f);
	TEST_ASSERT_EQUAL_UINT8(6, f[1].data[6]);
	TEST_ASSERT_EQUAL_HEX8(0x00, f[5].data[6]);		// 0x18F30001: six modules, bytes 6-7 empty
	// The ME3000SP keeps the wider range
	LithiumCan::Settings g = lithiumSettings(LithiumCan::Variant::SofarGeneralLithium);
	g.modules = 9;
	TEST_ASSERT_EQUAL_UINT8(9, LithiumCan::moduleCount(st, g));
}

void test_lithium_inverter_limits_follow_type_code()
{
	// SMILE5 type 24: 57.6 V charge, 48.0 V discharge cut (flash 0x080097AA-0x08009818)
	AntBms::Status st = captured();
	LithiumCan::Settings s = lithiumSettings(LithiumCan::Variant::Smile5);
	LithiumCan::Guard guard;
	CanFrame f[LithiumCan::MAX_FRAMES];
	LithiumCan::Summary sum;
	s.dischargeVoltageLimitPerCellMillivolts = 2180;	// 47.96 V: below 48.0 V, the inverter's floor does it
	LithiumCan::buildFrames(st, s, guard, f, &sum);
	TEST_ASSERT_FALSE(sum.dischargeBackstopActive);
	s.dischargeVoltageLimitPerCellMillivolts = 2200;	// 48.4 V: tighter, our backstop acts
	LithiumCan::buildFrames(st, s, guard, f, &sum);
	TEST_ASSERT_TRUE(sum.dischargeBackstopActive);
	// Type 30 is in the SMILE5's 54.0 V / 45.0 V group, so 48.4 V is still tighter than 45.0 V,
	// and a 55.0 V CVL is above 54.0 V: no charge backstop
	s.batteryTypeCode = 30;
	s.chargeVoltageLimitPerCellMillivolts = 2500;
	LithiumCan::buildFrames(st, s, guard, f, &sum);
	TEST_ASSERT_TRUE(sum.dischargeBackstopActive);
	TEST_ASSERT_FALSE(sum.chargeBackstopActive);
	s.dischargeVoltageLimitPerCellMillivolts = 2050;	// 45.1 V: within the 100 mV margin of 45.0 V
	LithiumCan::buildFrames(st, s, guard, f, &sum);
	TEST_ASSERT_FALSE(sum.dischargeBackstopActive);
	// The ME3000SP only knows 3 and 13 as 54.0 V: type 30 is 57.6 V there, so 55.0 V is tighter
	LithiumCan::Settings g = lithiumSettings(LithiumCan::Variant::SofarGeneralLithium);
	g.batteryTypeCode = 30;
	g.chargeVoltageLimitPerCellMillivolts = 2500;
	LithiumCan::buildFrames(st, g, guard, f, &sum);
	TEST_ASSERT_TRUE(sum.chargeBackstopActive);
}

void test_lithium_current_clamped_for_16_bit_inverter()
{
	// The ME3000SP keeps (d3..4 - 32000) * 10 in 16 bits: past +/-327.6 A it would wrap
	AntBms::Status st = captured();
	LithiumCan::Settings s = lithiumSettings(LithiumCan::Variant::SofarGeneralLithium);
	LithiumCan::Guard guard;
	CanFrame f[LithiumCan::MAX_FRAMES];
	st.currentDeciAmps = -5000;			// ANT -500 A -> +500 A charging as sent
	LithiumCan::buildFrames(st, s, guard, f);
	TEST_ASSERT_EQUAL_UINT16(32000 + 3276, (f[0].data[3] << 8) | f[0].data[4]);
	st.currentDeciAmps = 5000;
	LithiumCan::buildFrames(st, s, guard, f);
	TEST_ASSERT_EQUAL_UINT16(32000 - 3276, (f[0].data[3] << 8) | f[0].data[4]);
	st.currentDeciAmps = 43;			// Ordinary values untouched: -4.3 A
	LithiumCan::buildFrames(st, s, guard, f);
	TEST_ASSERT_EQUAL_UINT16(31957, (f[0].data[3] << 8) | f[0].data[4]);
}

void test_lithium_withdraw_when_stale()
{
	// BMS data stale: same frames, but nothing allowed and 0 W, so the inverter ramps its limits to 0
	for (LithiumCan::Variant v : { LithiumCan::Variant::SofarGeneralLithium, LithiumCan::Variant::Smile5 })
	{
		LithiumCan::Settings s = lithiumSettings(v);
		LithiumCan::Guard guard;
		CanFrame normal[LithiumCan::MAX_FRAMES];
		CanFrame f[LithiumCan::MAX_FRAMES];
		LithiumCan::Summary sum;
		const size_t n = LithiumCan::buildFrames(captured(), s, guard, normal);
		s.withdraw = true;
		TEST_ASSERT_EQUAL(n, LithiumCan::buildFrames(captured(), s, guard, f, &sum));
		TEST_ASSERT_FALSE(sum.chargeAllowed);
		TEST_ASSERT_FALSE(sum.dischargeAllowed);
		const uint8_t limits[8] = { 0x00, 0, 0, 0, 0, 0, 0x02, 0 };
		assertFrame(limits, f[1].data, 8);
		assertFrame(normal[0].data, f[0].data, 8);		// Main frame (voltage first) as normal
		for (size_t i = 2; i < n; i++)
		{
			TEST_ASSERT_EQUAL_HEX32(normal[i].id, f[i].id);
			assertFrame(normal[i].data, f[i].data, 8);	// Alarms stay all zero, no handshake
		}
	}
}

// ---- TestBattery ---------------------------------------------------------------------------

void test_test_battery_frame_decodes()
{
	TestBattery::Params p = TestBattery::defaults();
	p.cells = 16;
	p.cellMillivolts = 3300;
	p.spreadMillivolts = 20;
	p.soc = 55;
	p.currentDeciAmps = 125;		// Charging 12.5 A, as the inverter should see it
	p.temperatureC = 25;
	p.chargeMosfetOn = false;
	uint8_t frame[AntBms::FRAME_LENGTH];
	TestBattery::buildFrame(p, frame);

	AntBms::Status s;
	TEST_ASSERT_EQUAL(static_cast<int>(AntBms::FrameResult::Ok), static_cast<int>(AntBms::decode(frame, 16, s)));
	TEST_ASSERT_EQUAL_UINT8(16, s.cells);
	TEST_ASSERT_EQUAL_UINT8(55, s.soc);
	TEST_ASSERT_EQUAL_UINT16(3290, s.minCellMillivolts);
	TEST_ASSERT_EQUAL_UINT16(3310, s.maxCellMillivolts);
	TEST_ASSERT_TRUE(s.totalVoltageDeciVolts >= 527 && s.totalVoltageDeciVolts <= 529);
	TEST_ASSERT_EQUAL_INT32(-125, s.currentDeciAmps);		// ANT convention: negated
	TEST_ASSERT_EQUAL_INT16(25, s.temperatures[AntBms::TEMPERATURE_SENSOR_1]);
	TEST_ASSERT_EQUAL_UINT8(0, s.chargeMosfetStatus);
	TEST_ASSERT_EQUAL_UINT8(1, s.dischargeMosfetStatus);

	// And the inverter sees +12.5 A
	PylonCan::Settings ps = pylonSettings(PylonCan::Profile::Legacy);
	TEST_ASSERT_EQUAL_INT16(125, PylonCan::batteryCurrentDeciAmps(s, ps));
}

void test_test_battery_defaults_match_the_capture()
{
	uint8_t frame[AntBms::FRAME_LENGTH];
	TestBattery::buildFrame(TestBattery::defaults(), frame);
	AntBms::Status s;
	TEST_ASSERT_EQUAL(static_cast<int>(AntBms::FrameResult::Ok), static_cast<int>(AntBms::decode(frame, 22, s)));
	TEST_ASSERT_EQUAL_UINT8(99, s.soc);
	TEST_ASSERT_EQUAL_INT32(43, s.currentDeciAmps);
	TEST_ASSERT_TRUE(s.totalVoltageDeciVolts >= 558 && s.totalVoltageDeciVolts <= 561);
}

int main(int, char**)
{
	UNITY_BEGIN();
	RUN_TEST(test_decode_captured_frame);
	RUN_TEST(test_decode_rejects_wrong_cell_count_and_checksum);
	RUN_TEST(test_parser_finds_frame_after_noise);
	RUN_TEST(test_pylon_legacy_is_unchanged);
	RUN_TEST(test_pylon_spec);
	RUN_TEST(test_lithium_general_lithium_frames);
	RUN_TEST(test_lithium_power_limit_round_trips_through_the_inverter_sum);
	RUN_TEST(test_lithium_smile5_extras);
	RUN_TEST(test_lithium_smile5_options_off_and_status_frame);
	RUN_TEST(test_lithium_no_backstop_when_limits_match_the_inverter);
	RUN_TEST(test_lithium_charge_backstop_with_hysteresis);
	RUN_TEST(test_lithium_discharge_backstop_and_mosfet_flags);
	RUN_TEST(test_lithium_soc_and_modules);
	RUN_TEST(test_lithium_inverter_limits_follow_type_code);
	RUN_TEST(test_lithium_current_clamped_for_16_bit_inverter);
	RUN_TEST(test_lithium_withdraw_when_stale);
	RUN_TEST(test_test_battery_frame_decodes);
	RUN_TEST(test_test_battery_defaults_match_the_capture);
	return UNITY_END();
}
