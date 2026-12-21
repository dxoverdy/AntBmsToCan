/*
Ui.cpp - the front panel: status pages and the menu.

Navigation is a stack of screens: SET/MID/RIGHT go in, BACK/LEFT come out one level.
Screen kinds:
	status   - the LEFT/RIGHT status pages
	menu     - a list from one of the menu tables below; the right column shows current values
	page     - scrolling pages: a setting's explanation, CAN received / sent, BMS counters
	edit     - the editor: one value (number or choice)
	text     - the text editor (WiFi name, network, password)
	confirm  - "are you sure" before anything that changes what the inverter is told
	result   - a short message that times out back to where it came from

Every setting comes from the table in Settings.cpp: its menu label, explanation, range and unit.
Layout, keys, the screen stack, editor, confirm and WiFi screens are AlphaRTU2TCP's.
*/
#include "Ui.h"

#include <WiFi.h>
#include <stdarg.h>

#include "config.h"
#include "Battery.h"
#include "Buttons.h"
#include "Display.h"
#include "Log.h"
#include "ModbusTcp.h"
#include "Net.h"
#include "Settings.h"
#include "Timing.h"

namespace diag
{
	uint32_t starts();
	uint32_t crashes();
}

namespace
{
	// ==========================================================================================
	// Layout and basic drawing
	// ==========================================================================================
	constexpr int16_t ROW_Y[] = { 12, 22, 32, 42, 52 };
	constexpr uint8_t ROWS = 5;
	constexpr uint8_t COLS = display::COLUMNS;
	constexpr uint32_t REDRAW_MS = 500;
	constexpr uint32_t RESULT_SHOW_MS = 4000;
	constexpr uint32_t ACTIVITY_SHOW_MS = 300;		// How long an arrow stays after a frame goes out / comes in

	// Classic 5x7 font: 0x1A is a right arrow, 0x1B a left arrow
	constexpr char ARROW_RIGHT = '\x1A';
	constexpr char ARROW_LEFT = '\x1B';

	Adafruit_SH1106G& g() { return display::gfx(); }
	bool txShown = false;
	bool rxShown = false;

	bool recent(uint32_t at, uint32_t now) { return at != 0 && now - at < ACTIVITY_SHOW_MS; }

	// Header: title on the left; flags on the right:
	//   T test battery / P CAN paused / L listening only   B fresh BMS data   W WiFi   digit: Modbus clients
	//   -> a CAN frame just went out    <- a CAN frame just came in
	void drawHeader(const char* title)
	{
		g().setTextColor(SH110X_WHITE);
		g().setCursor(0, 0);
		char shortTitle[16];		// 15 characters, so the title never runs into the flags
		strlcpy(shortTitle, title, sizeof(shortTitle));
		g().print(shortTitle);
		const battery::Snapshot s = battery::snapshot();
		const uint8_t clients = modbustcp::clientCount();
		const bool fresh = s.haveStatus && s.statusAgeMs <= static_cast<uint32_t>(settings::value(S_BMS_STALE_MS));
		char flags[8];
		snprintf(flags, sizeof(flags), "%c%c%c%c%c%c",
				 settings::value(S_TEST_BATTERY) ? 'T' : settings::value(S_PAUSE_CAN) ? 'P' : settings::value(S_LISTEN_ONLY) ? 'L' : ' ',
				 fresh ? 'B' : ' ', net::wifiConnected() ? 'W' : ' ',
				 clients ? static_cast<char>('0' + (clients > 9 ? 9 : clients)) : ' ',
				 txShown ? ARROW_RIGHT : ' ', rxShown ? ARROW_LEFT : ' ');
		g().setCursor(display::WIDTH - 6 * 6, 0);
		g().print(flags);
		g().drawFastHLine(0, 9, display::WIDTH, SH110X_WHITE);
	}

	// A row with left- and right-aligned text; inverted when highlighted.
	void drawRow(uint8_t row, const char* left, const char* right = nullptr, bool highlight = false)
	{
		if (row >= ROWS)
		{
			return;
		}
		const int16_t y = ROW_Y[row];
		if (highlight)
		{
			g().fillRect(0, y - 1, display::WIDTH, 10, SH110X_WHITE);
			g().setTextColor(SH110X_BLACK);
		}
		else
		{
			g().setTextColor(SH110X_WHITE);
		}
		// Shorten the left text if it would run into the right-hand value.
		const size_t rightLen = right ? strlen(right) : 0;
		const size_t room = rightLen ? (COLS > rightLen + 1 ? COLS - rightLen - 1 : 0) : COLS;
		char leftFit[COLS + 1];
		strlcpy(leftFit, left, room + 1 < sizeof(leftFit) ? room + 1 : sizeof(leftFit));
		g().setCursor(highlight ? 2 : 0, y);
		g().print(leftFit);
		if (right && *right)
		{
			g().setCursor(display::WIDTH - static_cast<int16_t>(strlen(right)) * 6 - (highlight ? 2 : 0), y);
			g().print(right);
		}
		g().setTextColor(SH110X_WHITE);
	}

	void drawRowf(uint8_t row, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
	void drawRowf(uint8_t row, const char* fmt, ...)
	{
		char text[48];
		va_list args;
		va_start(args, fmt);
		vsnprintf(text, sizeof(text), fmt, args);
		va_end(args);
		drawRow(row, text);
	}

	void drawFooter(const char* text)
	{
		g().setCursor(0, ROW_Y[ROWS - 1] + 2);
		g().print(text);
	}

	void formatAge(char* out, size_t size, uint32_t ms)
	{
		if (ms == UINT32_MAX) snprintf(out, size, "never");
		else if (ms < 10000) snprintf(out, size, "%lu.%lus", static_cast<unsigned long>(ms / 1000), static_cast<unsigned long>((ms / 100) % 10));
		else if (ms < 120000) snprintf(out, size, "%lus", static_cast<unsigned long>(ms / 1000));
		else if (ms < 7200000) snprintf(out, size, "%lum", static_cast<unsigned long>(ms / 60000));
		else snprintf(out, size, "%luh", static_cast<unsigned long>(ms / 3600000));
	}

	void formatUptime(char* out, size_t size, uint64_t ms)
	{
		const uint32_t minutes = static_cast<uint32_t>(ms / 60000);
		if (minutes >= 1440) snprintf(out, size, "%lud %02luh", static_cast<unsigned long>(minutes / 1440), static_cast<unsigned long>((minutes / 60) % 24));
		else snprintf(out, size, "%luh %02lum", static_cast<unsigned long>(minutes / 60), static_cast<unsigned long>(minutes % 60));
	}

	// 0.1 units with sign, e.g. -43 -> "-4.3"
	void formatTenths(char* out, size_t size, int32_t v)
	{
		snprintf(out, size, "%s%ld.%ld", v < 0 ? "-" : "", static_cast<long>((v < 0 ? -v : v) / 10), static_cast<long>((v < 0 ? -v : v) % 10));
	}

	void formatWatts(char* out, size_t size, int32_t watts)
	{
		if (watts >= 10000 || watts <= -10000) snprintf(out, size, "%.1fkW", watts / 1000.0);
		else snprintf(out, size, "%ldW", static_cast<long>(watts));
	}

	// ==========================================================================================
	// Screen stack
	// ==========================================================================================
	enum class Kind : uint8_t { status, menu, edit, confirm, result, page, text };
	enum class PageId : uint8_t { none, setting, canReceived, canSent, bmsCounters, wifiStatus, wifiJoin };

	struct Menu;

	struct Frame
	{
		Kind kind = Kind::status;
		const Menu* menu = nullptr;
		PageId page = PageId::none;
		uint8_t index = 0;		// Selected row (menus) / status page number / setting (setting pages)
		uint8_t top = 0;		// First visible row (menus, scrolling pages)
	};

	constexpr uint8_t STACK_DEPTH = 8;
	Frame stack[STACK_DEPTH];
	uint8_t depth = 1;			// stack[0] is always the status pages
	bool safe = false;
	bool dirty = true;
	uint32_t lastActivity = 0;
	uint32_t lastDraw = 0;

	Frame& top() { return stack[depth - 1]; }

	void push(const Frame& f)
	{
		if (depth < STACK_DEPTH)
		{
			stack[depth++] = f;
		}
		dirty = true;
	}

	void pop()
	{
		if (depth > 1)
		{
			depth--;
		}
		dirty = true;
	}

	void goHome()
	{
		depth = 1;
		dirty = true;
	}

	// ==========================================================================================
	// Menus
	// ==========================================================================================
	struct Item
	{
		const char* label;
		void (*open)(uint8_t arg);			// What SET does
		uint8_t arg;
		void (*value)(uint8_t arg, char* out, size_t size);	// Right column, or nullptr
	};

	struct Menu
	{
		const char* title;
		const Item* items;
		uint8_t count;
		void (*onEnter)();					// nullptr if none
	};

	void openSub(uint8_t which);		// Defined with the menu tables

	void openMenu(const Menu* m)
	{
		Frame f;
		f.kind = Kind::menu;
		f.menu = m;
		push(f);
		if (m->onEnter)
		{
			m->onEnter();
		}
	}

	void openPage(PageId id, uint8_t index = 0)
	{
		Frame f;
		f.kind = Kind::page;
		f.page = id;
		f.index = index;
		push(f);
	}

	// ==========================================================================================
	// Result and confirm screens
	// ==========================================================================================
	char resultTitle[COLS + 1] = "";
	char resultLines[3][COLS + 1] = {};
	uint32_t resultShownAt = 0;

	void showResult(const char* title, const char* l0, const char* l1 = "", const char* l2 = "")
	{
		strlcpy(resultTitle, title, sizeof(resultTitle));
		strlcpy(resultLines[0], l0 ? l0 : "", sizeof(resultLines[0]));
		strlcpy(resultLines[1], l1 ? l1 : "", sizeof(resultLines[1]));
		strlcpy(resultLines[2], l2 ? l2 : "", sizeof(resultLines[2]));
		resultShownAt = millis();
		Frame f;
		f.kind = Kind::result;
		push(f);
	}

	char confirmTitle[COLS + 1] = "";
	char confirmLines[4][COLS + 1] = {};
	void (*confirmYes)() = nullptr;

	void askConfirm(const char* title, void (*onYes)(), const char* l0, const char* l1 = "", const char* l2 = "", const char* l3 = "")
	{
		strlcpy(confirmTitle, title, sizeof(confirmTitle));
		strlcpy(confirmLines[0], l0, sizeof(confirmLines[0]));
		strlcpy(confirmLines[1], l1, sizeof(confirmLines[1]));
		strlcpy(confirmLines[2], l2, sizeof(confirmLines[2]));
		strlcpy(confirmLines[3], l3, sizeof(confirmLines[3]));
		confirmYes = onYes;
		Frame f;
		f.kind = Kind::confirm;
		push(f);
	}

	// "Working..." straight away, for the things that take a moment (a WiFi scan).
	void showBusy(const char* title, const char* line)
	{
		g().clearDisplay();
		drawHeader(title);
		drawRow(1, line);
		drawRow(2, "please wait...");
		display::show();
	}

	void discardKeys()
	{
		KeyEvent e;
		while (buttons::next(e)) {}
	}

	// ==========================================================================================
	// Scrolling pages: lines are (re)built on every draw, so live pages stay live.
	// ==========================================================================================
	constexpr uint8_t MAX_LINES = 64;
	char lines[MAX_LINES][COLS + 1];
	uint8_t lineCount = 0;

	void addLine(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
	void addLine(const char* fmt, ...)
	{
		if (lineCount >= MAX_LINES) return;
		va_list args;
		va_start(args, fmt);
		vsnprintf(lines[lineCount++], COLS + 1, fmt, args);
		va_end(args);
	}

	// Adds text word-wrapped to 20 columns (the scroll bar uses the last one)
	void addWrapped(const char* text)
	{
		constexpr size_t WIDTH = COLS - 1;
		const char* p = text;
		while (*p && lineCount < MAX_LINES)
		{
			size_t take = strlen(p);
			if (take > WIDTH)
			{
				take = WIDTH;
				while (take > 0 && p[take] != ' ') take--;	// Break at a space if there is one
				if (take == 0) take = WIDTH;
			}
			snprintf(lines[lineCount++], COLS + 1, "%.*s", static_cast<int>(take), p);
			p += take;
			while (*p == ' ') p++;
		}
	}

	// The rows a scrolling page shows: a setting's page keeps its bottom row for the value
	uint8_t pageRows(bool settingPage) { return settingPage ? ROWS - 1 : ROWS; }

	void drawScrolling(uint8_t topRow, uint8_t rows)
	{
		for (uint8_t row = 0; row < rows && topRow + row < lineCount; row++)
		{
			drawRow(row, lines[topRow + row]);
		}
		if (lineCount > rows)		// Scroll position marker on the right edge
		{
			const int16_t height = 10 * rows;
			const int16_t h = height * rows / lineCount;
			const int16_t y = 11 + (height - h) * topRow / (lineCount - rows);
			g().fillRect(display::WIDTH - 2, y, 2, h, SH110X_WHITE);
		}
	}

	// ==========================================================================================
	// Status pages
	// ==========================================================================================
	const char* const PAGE_TITLES[] = { "Battery", "Cells", "BMS", "CAN", "Network", "System" };
	constexpr uint8_t PAGE_COUNT = 6;

	bool noBmsData(const battery::Snapshot& s)
	{
		if (s.haveStatus)
		{
			return false;
		}
		drawRow(0, "No BMS data yet");
		drawRow(1, settings::value(S_TEST_BATTERY) ? "Test battery starting" : "Listening on GPIO16");
		drawRow(2, "CAN", battery::txStateName(s.tx));
		drawRowf(3, "Frames ok %lu bad %lu", static_cast<unsigned long>(s.counters.bmsValidFrames),
				 static_cast<unsigned long>(s.counters.bmsBadChecksum + s.counters.bmsBadCellCount + s.counters.bmsPartialFrames));
		return true;
	}

	// Current as the inverter sees it: positive = charging
	int32_t chargeCurrentDeciAmps(const AntBms::Status& st)
	{
		return settings::value(S_CURRENT_SIGN) ? st.currentDeciAmps : -st.currentDeciAmps;
	}

	bool temperatureRange(const AntBms::Status& st, int16_t& low, int16_t& high)
	{
		bool found = false;
		for (size_t i = AntBms::TEMPERATURE_SENSOR_1; i <= AntBms::TEMPERATURE_SENSOR_4; i++)
		{
			const int16_t t = st.temperatures[i];
			if (t <= AntBms::TEMPERATURE_NOT_CONNECTED) continue;
			if (!found || t < low) low = t;
			if (!found || t > high) high = t;
			found = true;
		}
		return found;
	}

	void drawBattery()
	{
		const battery::Snapshot s = battery::snapshot();
		if (noBmsData(s)) return;
		const AntBms::Status& st = s.status;
		char text[48], right[48];

		// SOC, large
		g().setTextSize(2);
		g().setCursor(0, ROW_Y[0]);
		snprintf(text, sizeof(text), "%u%%", st.soc);
		g().print(text);
		g().setTextSize(1);

		char number[16];
		formatTenths(number, sizeof(number), st.totalVoltageDeciVolts);
		snprintf(right, sizeof(right), "%sV", number);
		drawRow(0, "", right);
		const int32_t amps = chargeCurrentDeciAmps(st);
		formatTenths(number, sizeof(number), amps);
		snprintf(right, sizeof(right), "%sA", number);
		drawRow(1, "", right);

		const int32_t watts = st.powerWatts < 0 ? -st.powerWatts : st.powerWatts;
		formatWatts(right, sizeof(right), watts);
		drawRow(2, amps > 2 ? "Charging" : amps < -2 ? "Discharging" : "Idle", amps > 2 || amps < -2 ? right : "");

		snprintf(text, sizeof(text), "Cells %u.%03u-%u.%03uV", st.minCellMillivolts / 1000, st.minCellMillivolts % 1000,
				 st.maxCellMillivolts / 1000, st.maxCellMillivolts % 1000);
		drawRow(3, text);

		int16_t low = 0, high = 0;
		if (s.statusAgeMs > static_cast<uint32_t>(settings::value(S_BMS_STALE_MS)))
		{
			formatAge(right, sizeof(right), s.statusAgeMs);
			drawRow(4, "BMS data old!", right);
		}
		else if (temperatureRange(st, low, high))
		{
			if (low == high) snprintf(text, sizeof(text), "Temp %dC", high);
			else snprintf(text, sizeof(text), "Temp %d-%dC", low, high);
			drawRow(4, text, st.chargeMosfetStatus == AntBms::MOSFET_STATUS_ON && st.dischargeMosfetStatus == AntBms::MOSFET_STATUS_ON ? "MOS ok" : "MOS OFF");
		}
		else
		{
			snprintf(text, sizeof(text), "MOSFET %dC", st.temperatures[AntBms::TEMPERATURE_MOSFET]);
			drawRow(4, text);
		}
	}

	void drawCells()
	{
		const battery::Snapshot s = battery::snapshot();
		if (noBmsData(s)) return;
		const AntBms::Status& st = s.status;
		char text[48];
		snprintf(text, sizeof(text), "H%u.%03u#%u L%u.%03u#%u", st.maxCellMillivolts / 1000, st.maxCellMillivolts % 1000,
				 st.cellWithHighestVoltage, st.minCellMillivolts / 1000, st.minCellMillivolts % 1000, st.cellWithLowestVoltage);
		drawRow(0, text);
		const uint16_t delta = st.maxCellMillivolts > st.minCellMillivolts ? st.maxCellMillivolts - st.minCellMillivolts : 0;
		snprintf(text, sizeof(text), "Diff %umV", delta);
		drawRow(1, text, st.balancerStatus == AntBms::BALANCER_STATUS_BALANCING ? "balancing" : st.balancerStatus == 0 ? "bal off" : "bal on");

		// A bar per cell, scaled between the lowest and highest so small differences show
		const uint8_t n = st.cells;
		if (n == 0) return;
		const int16_t areaTop = 32, areaBottom = 63;
		const int16_t width = display::WIDTH / n;
		const int16_t barWidth = width > 2 ? width - 1 : width;
		const int16_t x0 = (display::WIDTH - width * n) / 2;
		for (uint8_t i = 0; i < n; i++)
		{
			const uint16_t mv = st.cellMillivolts[i];
			const int32_t span = delta > 0 ? delta : 1;
			const int16_t h = static_cast<int16_t>(4 + ((static_cast<int32_t>(mv) - st.minCellMillivolts) * (areaBottom - areaTop - 4)) / span);
			const int16_t x = x0 + i * width;
			if (i + 1 == st.cellWithLowestVoltage) g().drawRect(x, areaBottom - h + 1, barWidth, h, SH110X_WHITE);
			else g().fillRect(x, areaBottom - h + 1, barWidth, h, SH110X_WHITE);
		}
	}

	void drawBms()
	{
		const battery::Snapshot s = battery::snapshot();
		if (noBmsData(s)) return;
		const AntBms::Status& st = s.status;
		char text[48], a[16], b[16];
		const uint32_t remain = st.capacityRemainingMicroAmpHours / 100000;		// 0.1 Ah
		const uint32_t total = st.totalCapacityMicroAmpHours / 100000;
		formatTenths(a, sizeof(a), static_cast<int32_t>(remain));
		formatTenths(b, sizeof(b), static_cast<int32_t>(total));
		snprintf(text, sizeof(text), "Ah %s/%s", a, b);
		drawRow(0, text);
		formatTenths(a, sizeof(a), st.currentDeciAmps);
		snprintf(text, sizeof(text), "%s%sA", st.currentDeciAmps > 0 ? "+" : "", a);
		drawRow(1, "ANT current", text);
		snprintf(text, sizeof(text), "MOSFET %dC Bal %dC", st.temperatures[AntBms::TEMPERATURE_MOSFET], st.temperatures[AntBms::TEMPERATURE_BALANCER]);
		drawRow(2, text);
		snprintf(text, sizeof(text), "Chg %s", AntBms::chargeMosfetStatusText(st.chargeMosfetStatus));
		drawRow(3, text);
		snprintf(text, sizeof(text), "Dis %s", AntBms::dischargeMosfetStatusText(st.dischargeMosfetStatus));
		drawRow(4, text);
	}

	void drawCan()
	{
		const battery::Snapshot s = battery::snapshot();
		char text[64], right[48], age[12];
		static const char* const SHORT[] = { "ME3000 Pylon", "ME3000 GenLi", "SMILE5" };
		snprintf(right, sizeof(right), "%uk %s", s.kbps, s.extendedIds ? "29b" : "11b");
		drawRow(0, SHORT[static_cast<uint8_t>(s.inverter) < 3 ? static_cast<uint8_t>(s.inverter) : 0], right);

		if (s.tx == battery::TxState::sending)
		{
			formatAge(age, sizeof(age), s.lastCycleAgeMs);
			snprintf(right, sizeof(right), "%u/%u %s", s.lastSent, s.lastTotal, age);
			drawRow(1, s.lastSent == s.lastTotal ? "Sending" : "Sending!", right);
		}
		else
		{
			drawRow(1, battery::txStateName(s.tx));
		}

		formatAge(age, sizeof(age), s.inverterAgeMs);
		drawRow(2, "Inverter heard", age);

		if (s.inverter == InverterMode::me3000Pylon)
		{
			char v[16], c[16], d[16];
			formatTenths(v, sizeof(v), settings::value(S_CVL) * settings::value(S_CELLS) / 100);
			formatTenths(c, sizeof(c), settings::value(S_CCL));
			formatTenths(d, sizeof(d), settings::value(S_DCL));
			snprintf(text, sizeof(text), "%sV %s/%sA", v, c, d);
			drawRow(3, text);
		}
		else
		{
			snprintf(text, sizeof(text), "Chg %s Dis %s", s.chargeAllowed ? "on" : "OFF", s.dischargeAllowed ? "on" : "OFF");
			snprintf(right, sizeof(right), "%u mod", s.modules);
			drawRow(3, text, right);
		}

		snprintf(text, sizeof(text), "%s TX%u RX%u", s.controller ? "TWAI" : "MCP", s.tec, s.rec);
		snprintf(right, sizeof(right), "fail %lu", static_cast<unsigned long>(s.counters.canCyclesFailed));
		drawRow(4, text, right);
	}

	void drawNetwork()
	{
		char right[COLS + 1];
		if (net::wifiConnected())
		{
			snprintf(right, sizeof(right), "%ddBm", WiFi.RSSI());
			drawRow(0, WiFi.SSID().c_str(), right);
			drawRow(1, "IP", WiFi.localIP().toString().c_str());
		}
		else
		{
			drawRow(0, net::ssid(), "down");
			drawRow(1, "Not connected");
		}
		drawRow(2, "Name", net::hostname());
		const uint8_t clients = modbustcp::clientCount();
		snprintf(right, sizeof(right), "%u client%s", clients, clients == 1 ? "" : "s");
		drawRow(3, "Modbus :502", ENABLE_MODBUS_TCP ? right : "off");
		drawRow(4, "Log", "nc <name> 23");
	}

	void drawSystem()
	{
		const battery::Snapshot s = battery::snapshot();
		char right[COLS + 1];
		drawRow(0, "Firmware", FW_VERSION);
		formatUptime(right, sizeof(right), uptimeMs());
		drawRow(1, "Up", right);
		snprintf(right, sizeof(right), "%lu (%lu crash)", static_cast<unsigned long>(diag::starts()), static_cast<unsigned long>(diag::crashes()));
		drawRow(2, "Starts", right);
		snprintf(right, sizeof(right), "%luKB", static_cast<unsigned long>(ESP.getFreeHeap() / 1024));
		drawRow(3, "Free memory", right);
		snprintf(right, sizeof(right), "%lums", static_cast<unsigned long>(s.taskLoopMaxMs));
		drawRow(4, "BMS/CAN task max", right);
	}

	// ==========================================================================================
	// Settings: explanation page -> editor -> (confirm) -> saved
	// ==========================================================================================
	void settingValue(uint8_t s, char* out, size_t size)
	{
		settings::format(static_cast<Setting>(s), settings::value(static_cast<Setting>(s)), out, size);
	}

	// The explanation, scrolled with UP/DOWN above the value, which stays on the bottom row
	void buildSettingLines(Setting s)
	{
		const SettingInfo& in = settings::info(s);
		lineCount = 0;
		addWrapped(in.help);
		addLine("%s", "");
		char value[24], detail[COLS + 1];
		settings::detail(s, settings::value(s), detail, sizeof(detail));
		if (detail[0]) addLine("%s", detail);
		settings::format(s, in.def, value, sizeof(value));
		addLine("Default: %s", value);
		if (in.flags & SF_VOLATILE) addLine("%s", "Not kept: off at restart");
		if (in.flags & SF_RESTART) addLine("%s", "Applies after restart");
	}

	// The pinned bottom row: the value now, and where SET leads
	void drawSettingValueRow(Setting s)
	{
		char value[24], text[48];
		settings::format(s, settings::value(s), value, sizeof(value));
		snprintf(text, sizeof(text), "Now %s", value);
		drawRow(ROWS - 1, text, "SET>", true);
	}

	void openSettingPage(uint8_t s)
	{
		openPage(PageId::setting, s);
	}

	// The editor: one value
	struct Editor
	{
		Setting setting = S_INVERTER;
		int32_t value = 0;
	};
	Editor editor;

	void openEditor(Setting s)
	{
		editor.setting = s;
		editor.value = settings::value(s);
		Frame f;
		f.kind = Kind::edit;
		push(f);
	}

	void adjustValue(int direction, uint32_t heldMs)
	{
		const SettingInfo& in = settings::info(editor.setting);
		const bool wraps = in.type != SettingType::number;
		int32_t step = in.step;
		// Hold to accelerate: x1, then x10, then x100 - but never jump more than a tenth of the range.
		int32_t multiplier = heldMs >= 3000 ? 100 : heldMs >= 1500 ? 10 : 1;
		const int32_t range = in.max - in.min;
		while (multiplier > 1 && step * multiplier > range / 10)
		{
			multiplier /= 10;
		}
		step *= multiplier;
		int32_t next = editor.value + direction * step;
		if (multiplier > 1)
		{
			next = (next / step) * step;	// Snap to round numbers
		}
		if (next > in.max) next = wraps ? in.min : in.max;
		if (next < in.min) next = wraps ? in.max : in.min;
		editor.value = next;
	}

	void drawEditor()
	{
		const SettingInfo& in = settings::info(editor.setting);
		char value[24], text[64];
		settings::format(editor.setting, editor.value, value, sizeof(value));
		drawRow(0, "Value", "");
		// The value, highlighted, right-aligned
		const int16_t w = static_cast<int16_t>(strlen(value)) * 6;
		const int16_t x = display::WIDTH - w - 2;
		g().fillRect(x - 1, ROW_Y[0] - 1, w + 2, 10, SH110X_WHITE);
		g().setTextColor(SH110X_BLACK);
		g().setCursor(x, ROW_Y[0]);
		g().print(value);
		g().setTextColor(SH110X_WHITE);

		settings::detail(editor.setting, editor.value, text, sizeof(text));
		drawRow(1, text);
		if (in.type == SettingType::number)
		{
			char lo[24], hi[24];
			settings::format(editor.setting, in.min, lo, sizeof(lo));
			settings::format(editor.setting, in.max, hi, sizeof(hi));
			snprintf(text, sizeof(text), "%s to %s", lo, hi);
			drawRow(2, text);
		}
		if (editor.value != settings::value(editor.setting))
		{
			settings::format(editor.setting, settings::value(editor.setting), value, sizeof(value));
			snprintf(text, sizeof(text), "was %s", value);
			drawRow(3, text);
		}
		drawFooter("SET save  BACK cancel");
	}

	void editorSave()
	{
		const Setting s = editor.setting;
		settings::set(s, editor.value, "panel");
		pop();							// The editor (and the confirm, if there was one, below)
		while (depth > 1 && top().kind != Kind::page) pop();
		char value[24];
		settings::format(s, settings::value(s), value, sizeof(value));
		showResult(settings::info(s).label, "Saved:", value,
				   (settings::info(s).flags & SF_RESTART) ? "After a restart" : "");
	}

	void editorConfirmed()
	{
		pop();		// The confirm screen
		editorSave();
	}

	void editorDone()
	{
		const SettingInfo& in = settings::info(editor.setting);
		if (editor.value == settings::value(editor.setting))
		{
			pop();
			return;
		}
		// Turning a debugging aid off, or anything without the flag, needs no question
		const bool turningOff = (in.flags & SF_VOLATILE) && editor.value == 0;
		if ((in.flags & SF_CONFIRM) && !turningOff)
		{
			char from[24], to[24], title[COLS + 1], l0[48], l1[48], l2[COLS + 1];
			settings::format(editor.setting, settings::value(editor.setting), from, sizeof(from));
			settings::format(editor.setting, editor.value, to, sizeof(to));
			snprintf(title, sizeof(title), "%s?", in.label);
			snprintf(l0, sizeof(l0), "From %s", from);
			snprintf(l1, sizeof(l1), "To   %s", to);
			settings::detail(editor.setting, editor.value, l2, sizeof(l2));
			askConfirm(title, editorConfirmed, l0, l1, l2, "");
			return;
		}
		editorSave();
	}

	// ==========================================================================================
	// Debugging pages
	// ==========================================================================================
	void hexLine(const CanFrame& f, char* out, size_t size)
	{
		char hex[18] = "";
		size_t n = 0;
		for (uint8_t b = 0; b < f.len && b < 8; b++)
		{
			n += snprintf(hex + n, sizeof(hex) - n, "%s%02X", b == 4 ? " " : "", f.data[b]);
		}
		snprintf(out, size, "  %s", hex);
	}

	void buildCanReceived()
	{
		lineCount = 0;
		battery::RxSummary rx[24];
		const uint8_t n = battery::received(rx, 24);
		if (n == 0)
		{
			addLine("%s", "Nothing received yet");
			addLine("%s", "since the last reset.");
			return;
		}
		for (uint8_t i = 0; i < n; i++)
		{
			char age[12], data[COLS + 1];
			formatAge(age, sizeof(age), rx[i].ageMs);
			addLine(rx[i].frame.extended ? "%08lX %5s %5lu" : "%8lX %5s %5lu", static_cast<unsigned long>(rx[i].frame.id), age,
					static_cast<unsigned long>(rx[i].count > 99999 ? 99999 : rx[i].count));
			hexLine(rx[i].frame, data, sizeof(data));
			addLine("%s", data);
		}
	}

	void buildCanSent()
	{
		lineCount = 0;
		battery::FrameRecord f[8];
		const uint8_t n = battery::lastCycle(f, 8);
		const battery::Snapshot s = battery::snapshot();
		char age[12];
		formatAge(age, sizeof(age), s.lastCycleAgeMs);
		addLine("Last cycle %s ago", age);
		if (n == 0) addLine("%s", battery::txStateName(s.tx));
		for (uint8_t i = 0; i < n; i++)
		{
			char data[COLS + 1];
			addLine(f[i].frame.extended ? "%08lX %s" : "%8lX %s", static_cast<unsigned long>(f[i].frame.id), f[i].ok ? "ok" : "FAILED");
			hexLine(f[i].frame, data, sizeof(data));
			addLine("%s", data);
		}
	}

	void buildBmsCounters()
	{
		lineCount = 0;
		const battery::Snapshot s = battery::snapshot();
		const battery::Counters& c = s.counters;
		char age[12];
		formatAge(age, sizeof(age), s.statusAgeMs);
		addLine("Last good frame %s", age);
		addLine("Valid       %lu", static_cast<unsigned long>(c.bmsValidFrames));
		addLine("Bad checksum %lu", static_cast<unsigned long>(c.bmsBadChecksum));
		addLine("Bad cells   %lu", static_cast<unsigned long>(c.bmsBadCellCount));
		if (c.bmsBadCellCount) addLine(" (said %u cells)", s.lastBadCellCount);
		addLine("Incomplete  %lu", static_cast<unsigned long>(c.bmsPartialFrames));
		addLine("Bytes thrown %lu", static_cast<unsigned long>(s.bmsDiscardedBytes));
		addLine("%s", "-- CAN --");
		addLine("Cycles ok   %lu", static_cast<unsigned long>(c.canCyclesOk));
		addLine("Cycles fail %lu", static_cast<unsigned long>(c.canCyclesFailed));
		addLine("Frames sent %lu", static_cast<unsigned long>(c.canFramesSent));
		addLine("Frames fail %lu", static_cast<unsigned long>(c.canFramesFailed));
		addLine("Skipped stale %lu", static_cast<unsigned long>(c.canCyclesSkippedStale));
		addLine("Re-inits    %lu", static_cast<unsigned long>(c.canReinitialisations));
		addLine("Received    %lu", static_cast<unsigned long>(c.inverterFrames));
		addLine("Errors TX%u RX%u f%02X", s.tec, s.rec, s.eflg);
		addLine("Task max pass %lums", static_cast<unsigned long>(s.taskLoopMaxMs));
		if (s.haveStatus)
		{
			const AntBms::Status& st = s.status;
			addLine("%s", "-- BMS --");
			addLine("Sensors %d %d %d %dC", st.temperatures[2], st.temperatures[3], st.temperatures[4], st.temperatures[5]);
			addLine("Cycled %luAh", static_cast<unsigned long>(st.cycleCapacityMilliAmpHours / 1000));
			addLine("BMS up %lud %02luh", static_cast<unsigned long>(st.uptimeSeconds / 86400), static_cast<unsigned long>((st.uptimeSeconds / 3600) % 24));
			addLine("Power %ldW", static_cast<long>(st.powerWatts));
			addLine("Balancer: %s", AntBms::balancerStatusText(st.balancerStatus));
		}
	}

	void resetConfirmed()
	{
		pop();
		battery::resetCounters();
		LOGF("Counters reset from the panel");
		showResult("Counters", "Reset");
	}

	void openReset(uint8_t)
	{
		askConfirm("Reset counters", resetConfirmed, "Zero the BMS and CAN", "counters and forget", "the frames received?");
	}

	void openPageItem(uint8_t page) { openPage(static_cast<PageId>(page)); }

	void restartConfirmed()
	{
		showBusy("Restart", "Restarting...");
		LOGF("Restart from the panel");
		delay(300);
		ESP.restart();
	}

	void openRestart(uint8_t)
	{
		askConfirm("Restart", restartConfirmed, "Restart AntBmsToCan?", "CAN stops for a", "few seconds.");
	}

	// ==========================================================================================
	// Text editor: UP/DOWN change the character under the cursor (hold to go faster), LEFT/RIGHT
	// move, MID deletes, SET keeps, BACK cancels.  Past the end, UP/DOWN add a character.
	// ==========================================================================================
	const char TEXT_ANY[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 !\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~";
	const char TEXT_HOSTNAME[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-";

	struct TextEditor
	{
		char title[COLS + 1] = "";
		char text[65] = "";
		uint8_t max = 0;
		uint8_t cursor = 0;
		const char* chars = TEXT_ANY;
		void (*done)() = nullptr;
	};
	TextEditor textEd;

	void openText(const char* title, const char* initial, uint8_t max, const char* chars, void (*done)())
	{
		textEd = TextEditor();
		strlcpy(textEd.title, title, sizeof(textEd.title));
		textEd.max = max < sizeof(textEd.text) - 1 ? max : sizeof(textEd.text) - 1;
		strlcpy(textEd.text, initial, textEd.max + 1);
		textEd.cursor = static_cast<uint8_t>(strlen(textEd.text));
		textEd.chars = chars;
		textEd.done = done;
		Frame f;
		f.kind = Kind::text;
		push(f);
	}

	void textAdjust(int direction, uint32_t heldMs)
	{
		const size_t len = strlen(textEd.text);
		const int n = static_cast<int>(strlen(textEd.chars));
		if (textEd.cursor >= len)
		{
			if (len >= textEd.max) return;
			textEd.text[len] = textEd.chars[direction > 0 ? 0 : n - 1];		// A new character
			textEd.text[len + 1] = '\0';
			return;
		}
		const char* at = strchr(textEd.chars, textEd.text[textEd.cursor]);
		int index = at ? static_cast<int>(at - textEd.chars) : 0;
		const int step = heldMs >= 3000 ? 10 : heldMs >= 1200 ? 3 : 1;
		index = ((index + direction * step) % n + n) % n;
		textEd.text[textEd.cursor] = textEd.chars[index];
	}

	void textKey(const KeyEvent& e)
	{
		const size_t len = strlen(textEd.text);
		if (e.key == Key::up) textAdjust(+1, e.heldMs);
		else if (e.key == Key::down) textAdjust(-1, e.heldMs);
		else if (e.key == Key::left) { if (textEd.cursor > 0) textEd.cursor--; }
		else if (e.key == Key::right) { if (textEd.cursor < len && textEd.cursor < textEd.max) textEd.cursor++; }
		else if (e.repeat) return;
		else if (e.key == Key::mid)
		{
			if (textEd.cursor < len) memmove(&textEd.text[textEd.cursor], &textEd.text[textEd.cursor + 1], len - textEd.cursor);
			else if (len > 0) { textEd.text[len - 1] = '\0'; textEd.cursor--; }
		}
		else if (e.key == Key::set && textEd.done) textEd.done();
		else if (e.key == Key::back) pop();
	}

	void drawText()
	{
		const size_t len = strlen(textEd.text);
		const uint8_t width = COLS;
		const uint8_t first = textEd.cursor >= width ? textEd.cursor - width + 1 : 0;
		const int16_t y = ROW_Y[0];
		for (uint8_t col = 0; col < width && first + col <= len; col++)
		{
			const uint8_t i = first + col;
			const char c = i < len ? textEd.text[i] : '_';
			const int16_t x = col * 6;
			if (i == textEd.cursor)
			{
				g().fillRect(x, y - 1, 6, 10, SH110X_WHITE);
				g().setTextColor(SH110X_BLACK);
			}
			g().setCursor(x, y);
			g().print(c);
			g().setTextColor(SH110X_WHITE);
		}
		char count[12];
		snprintf(count, sizeof(count), "%u/%u", static_cast<unsigned>(len), textEd.max);
		drawRow(2, "UP/DN char L/R move");
		drawRow(3, "MID delete", count);
		drawFooter("SET keep  BACK cancel");
	}

	// ==========================================================================================
	// WiFi: device name, network and password are edited here, then Connect tries them and goes
	// back to the network in use if they don't work.  Clear forgets the saved network and name.
	// ==========================================================================================
	char wifiName[sizeof(Settings::deviceName)] = "";
	char wifiNet[net::SSID_SIZE] = "";
	char wifiPass[net::PASSWORD_SIZE] = "";
	bool wifiPassEdited = false;

	void wifiLoad()
	{
		strlcpy(wifiName, net::hostname(), sizeof(wifiName));
		strlcpy(wifiNet, net::ssid(), sizeof(wifiNet));
		wifiPass[0] = '\0';
		wifiPassEdited = false;
	}

	enum WifiIndex : uint8_t { WIFI_STATUS, WIFI_NAME, WIFI_NET, WIFI_PASS };

	void wifiValue(uint8_t which, char* out, size_t size)
	{
		switch (which)
		{
		case WIFI_STATUS: snprintf(out, size, "%s", net::wifiConnected() ? "connected" : "down"); break;
		case WIFI_NAME: snprintf(out, size, "%s", wifiName); break;
		case WIFI_NET: snprintf(out, size, "%s", wifiNet); break;
		case WIFI_PASS:
			snprintf(out, size, "%s", !wifiPassEdited ? (strcmp(wifiNet, net::ssid()) == 0 ? "unchanged" : "not set")
										: wifiPass[0] ? "new" : "none");
			break;
		}
	}

	void wifiNameEdited()
	{
		if (!settings::validDeviceName(textEd.text))
		{
			pop();
			showResult("Device name", "Letters, digits and", "- only, not at the", "start or end");
			return;
		}
		strlcpy(wifiName, textEd.text, sizeof(wifiName));
		pop();
	}

	void wifiPassDone()
	{
		strlcpy(wifiPass, textEd.text, sizeof(wifiPass));
		wifiPassEdited = true;
		pop();
	}

	void openWifiPass(uint8_t)
	{
		openText("WiFi password", wifiPassEdited ? wifiPass : "", net::PASSWORD_SIZE - 1, TEXT_ANY, wifiPassDone);
	}

	// A network was chosen: a different, secured network needs its password next.
	void wifiNetChosen(const char* ssid, bool open)
	{
		const bool changed = strcmp(ssid, wifiNet) != 0;
		strlcpy(wifiNet, ssid, sizeof(wifiNet));
		if (changed)
		{
			wifiPass[0] = '\0';
			wifiPassEdited = open;		// An open network needs no password
			if (!open) openWifiPass(0);
		}
	}

	void wifiSsidTyped()
	{
		char typed[net::SSID_SIZE];
		strlcpy(typed, textEd.text, sizeof(typed));
		pop();		// The text editor
		pop();		// The network list
		if (typed[0]) wifiNetChosen(typed, false);
	}

	constexpr uint8_t WIFI_SCAN_MAX = 12;
	net::Network wifiFound[WIFI_SCAN_MAX];
	Item wifiScanItems[WIFI_SCAN_MAX + 1];
	Menu wifiScanMenu = { "Networks", wifiScanItems, 0, nullptr };

	void wifiScanValue(uint8_t i, char* out, size_t size)
	{
		snprintf(out, size, "%s%d", wifiFound[i].open ? "open " : "", wifiFound[i].rssi);
	}

	void wifiScanPicked(uint8_t i)
	{
		if (i >= wifiScanMenu.count - 1)
		{
			openText("Network name", "", net::SSID_SIZE - 1, TEXT_ANY, wifiSsidTyped);
			return;
		}
		pop();		// The list
		wifiNetChosen(wifiFound[i].ssid, wifiFound[i].open);
	}

	void openWifiScan(uint8_t)
	{
		showBusy("WiFi", "Looking for networks");
		const uint8_t n = net::scan(wifiFound, WIFI_SCAN_MAX);
		for (uint8_t i = 0; i < n; i++) wifiScanItems[i] = { wifiFound[i].ssid, wifiScanPicked, i, wifiScanValue };
		wifiScanItems[n] = { "Type a name...", wifiScanPicked, n, nullptr };
		wifiScanMenu.count = n + 1;
		discardKeys();
		openMenu(&wifiScanMenu);
	}

	void openWifiName(uint8_t)
	{
		openText("Device name", wifiName, sizeof(wifiName) - 1, TEXT_HOSTNAME, wifiNameEdited);
	}

	void wifiConnectConfirmed()
	{
		pop();
		net::join(wifiName, wifiNet, wifiPassEdited ? wifiPass : nullptr);
		openPage(PageId::wifiJoin);
	}

	void openWifiConnect(uint8_t)
	{
		char l0[48], l1[48], l2[48];		// askConfirm cuts them to the screen width
		snprintf(l0, sizeof(l0), "Join %s", wifiNet);
		snprintf(l1, sizeof(l1), "as %s?", wifiName);
		snprintf(l2, sizeof(l2), "Else back to %s", net::ssid());
		askConfirm("Connect", wifiConnectConfirmed, l0, l1, l2);
	}

	void wifiClearConfirmed()
	{
		pop();
		net::forget();
		wifiLoad();
		showResult("WiFi cleared", "Back to the built-in", net::ssid(), net::hostname());
	}

	void openWifiClear(uint8_t)
	{
		askConfirm("Clear WiFi", wifiClearConfirmed, "Forget the saved", "network and name?", "Back to built-in");
	}

	void openWifiStatus(uint8_t) { openPage(PageId::wifiStatus); }

	void drawWifiStatus()
	{
		char right[COLS + 1];
		drawRow(0, net::ssid(), net::onBuiltIn() ? "built-in" : "saved");
		if (net::wifiConnected())
		{
			drawRow(1, "IP", WiFi.localIP().toString().c_str());
			snprintf(right, sizeof(right), "%ddBm", WiFi.RSSI());
			drawRow(2, "Signal", right);
		}
		else
		{
			drawRow(1, "Not connected");
		}
		drawRow(3, "Name", net::hostname());
	}

	void drawWifiJoin()
	{
		char line[COLS + 1];
		switch (net::joinState())
		{
		case net::Join::trying:
			snprintf(line, sizeof(line), "Joining %s", net::joinSsid());
			drawRow(0, line);
			snprintf(line, sizeof(line), "%lus...", static_cast<unsigned long>(net::joinSeconds()));
			drawRow(1, line);
			break;
		case net::Join::joined:
			snprintf(line, sizeof(line), "Joined %s", net::joinSsid());
			drawRow(0, line);
			drawRow(1, "IP", net::wifiConnected() ? WiFi.localIP().toString().c_str() : "...");
			drawRow(2, "Saved");
			break;
		case net::Join::failed:
			snprintf(line, sizeof(line), "Couldn't join %s", net::joinSsid());
			drawRow(0, line);
			snprintf(line, sizeof(line), "Back to %s", net::ssid());
			drawRow(1, line);
			break;
		default: break;
		}
		drawFooter("BACK done");
	}

	// ==========================================================================================
	// Menu tables
	// ==========================================================================================
#define SETTING_ITEM(s) { settings::info(s).label, openSettingPage, s, settingValue }

	enum SubMenu : uint8_t { SUB_INVERTER, SUB_BATTERY, SUB_BMS, SUB_CAN, SUB_DEBUG, SUB_WIFI, SUB_DEVICE };

	const Item MAIN_ITEMS[] = {
		{ "Inverter", openSub, SUB_INVERTER, nullptr },
		{ "Battery", openSub, SUB_BATTERY, nullptr },
		{ "BMS link", openSub, SUB_BMS, nullptr },
		{ "CAN", openSub, SUB_CAN, nullptr },
		{ "Debugging", openSub, SUB_DEBUG, nullptr },
		{ "WiFi & name", openSub, SUB_WIFI, nullptr },
		{ "Device", openSub, SUB_DEVICE, nullptr },
	};
	const Menu MAIN_MENU = { "Menu", MAIN_ITEMS, sizeof(MAIN_ITEMS) / sizeof(MAIN_ITEMS[0]), nullptr };

	// Filled in ui::begin() (the labels come from the settings table)
	Item inverterItems[7], batteryItems[8], bmsItems[5], canItems[6], debugItems[17], deviceItems[4];
	Menu inverterMenu = { "Inverter", inverterItems, 0, nullptr };
	Menu batteryMenu = { "Battery", batteryItems, 0, nullptr };
	Menu bmsMenu = { "BMS link", bmsItems, 0, nullptr };
	Menu canMenu = { "CAN", canItems, 0, nullptr };
	Menu debugMenu = { "Debugging", debugItems, 0, nullptr };
	Menu deviceMenu = { "Device", deviceItems, 0, nullptr };

	const Item WIFI_ITEMS[] = {
		{ "Status", openWifiStatus, WIFI_STATUS, wifiValue },
		{ "Name", openWifiName, WIFI_NAME, wifiValue },
		{ "Network", openWifiScan, WIFI_NET, wifiValue },
		{ "Password", openWifiPass, WIFI_PASS, wifiValue },
		{ "Connect", openWifiConnect, 0, nullptr },
		{ "Clear", openWifiClear, 0, nullptr },
	};
	const Menu WIFI_MENU = { "WiFi & name", WIFI_ITEMS, sizeof(WIFI_ITEMS) / sizeof(WIFI_ITEMS[0]), wifiLoad };

	void fill(Menu& m, Item* items, const Setting* list, uint8_t count)
	{
		for (uint8_t i = 0; i < count; i++) items[i] = SETTING_ITEM(list[i]);
		m.count = count;
	}

	void buildMenus()
	{
		static const Setting INVERTER[] = { S_INVERTER, S_CAN_PROFILE, S_FLAGS_FROM_BMS, S_TYPE_CODE, S_MODULES, S_ANNOUNCE, S_EXTRA_FRAMES };
		static const Setting BATTERY[] = { S_CELLS, S_CVL, S_DVL, S_CCL, S_DCL, S_SOH, S_CURRENT_SIGN, S_POWER_FROM_BMS };
		static const Setting BMS[] = { S_BMS_REQUESTS, S_BMS_REQUEST_MS, S_BMS_STALE_MS, S_BMS_GAP_MS, S_RUN_PIN };
		static const Setting CAN[] = { S_CAN_CONTROLLER, S_CAN_SEND_MS, S_CAN_ATTEMPTS, S_CAN_ONE_SHOT, S_CAN_HEALTH_MS, S_WATCHDOG_S };
		static const Setting DEBUG[] = { S_TEST_BATTERY, S_TEST_SOC, S_TEST_CURRENT, S_TEST_CELL_MV, S_TEST_SPREAD_MV, S_TEST_TEMP,
										 S_TEST_CHG_MOS, S_TEST_DIS_MOS, S_PAUSE_CAN, S_LISTEN_ONLY, S_S5_STATUS_FRAME, S_S5_STATUS_VALUE,
										 S_LOG_LEVEL };
		static const Setting DEVICE[] = { S_SCREEN_TIMEOUT, S_MODBUS_WRITES };
		fill(inverterMenu, inverterItems, INVERTER, sizeof(INVERTER));
		fill(batteryMenu, batteryItems, BATTERY, sizeof(BATTERY));
		fill(bmsMenu, bmsItems, BMS, sizeof(BMS));
		fill(canMenu, canItems, CAN, sizeof(CAN));

		// Debugging: the live pages first, then the test battery and experiments
		uint8_t n = 0;
		debugItems[n++] = { "CAN received", openPageItem, static_cast<uint8_t>(PageId::canReceived), nullptr };
		debugItems[n++] = { "CAN sent", openPageItem, static_cast<uint8_t>(PageId::canSent), nullptr };
		debugItems[n++] = { "Counters", openPageItem, static_cast<uint8_t>(PageId::bmsCounters), nullptr };
		for (uint8_t i = 0; i < sizeof(DEBUG); i++) debugItems[n++] = SETTING_ITEM(DEBUG[i]);
		debugItems[n++] = { "Reset counters", openReset, 0, nullptr };
		debugMenu.count = n;

		n = 0;
		for (uint8_t i = 0; i < sizeof(DEVICE); i++) deviceItems[n++] = SETTING_ITEM(DEVICE[i]);
		deviceItems[n++] = { "Restart", openRestart, 0, nullptr };
		deviceMenu.count = n;
	}

	void openSub(uint8_t which)
	{
		static const Menu* const SUBS[] = { &inverterMenu, &batteryMenu, &bmsMenu, &canMenu, &debugMenu, &WIFI_MENU, &deviceMenu };
		openMenu(SUBS[which]);
	}

	void drawMenu(Frame& f)
	{
		const Menu& m = *f.menu;
		if (f.index < f.top) f.top = f.index;
		if (f.index >= f.top + ROWS) f.top = f.index - ROWS + 1;
		for (uint8_t row = 0; row < ROWS && f.top + row < m.count; row++)
		{
			const uint8_t i = f.top + row;
			char value[COLS + 1] = "";
			if (m.items[i].value)
			{
				m.items[i].value(m.items[i].arg, value, sizeof(value));
			}
			drawRow(row, m.items[i].label, value, i == f.index);
		}
	}

	// ==========================================================================================
	// Keys
	// ==========================================================================================
	bool isSelect(Key k) { return k == Key::set || k == Key::mid; }
	bool isBack(Key k) { return k == Key::back || k == Key::left; }

	// (Re)build a scrolling page's lines
	void buildPage(const Frame& f)
	{
		switch (f.page)
		{
		case PageId::setting: buildSettingLines(static_cast<Setting>(f.index)); break;
		case PageId::canReceived: buildCanReceived(); break;
		case PageId::canSent: buildCanSent(); break;
		case PageId::bmsCounters: buildBmsCounters(); break;
		default: lineCount = 0; break;
		}
	}

	void onKey(const KeyEvent& e)
	{
		if (safe)
		{
			return;
		}
		Frame& f = top();
		switch (f.kind)
		{
		case Kind::status:
			if (e.repeat) break;
			if (e.key == Key::left) f.index = (f.index + PAGE_COUNT - 1) % PAGE_COUNT;
			else if (e.key == Key::right) f.index = (f.index + 1) % PAGE_COUNT;
			else if (isSelect(e.key)) openMenu(&MAIN_MENU);
			else if (e.key == Key::back) display::setAwake(false);
			break;

		case Kind::menu:
		{
			const uint8_t count = f.menu->count;
			if (e.key == Key::up) f.index = (f.index + count - 1) % count;
			else if (e.key == Key::down) f.index = (f.index + 1) % count;
			else if (e.repeat) break;
			else if (isBack(e.key)) pop();
			else if (isSelect(e.key) || e.key == Key::right)
			{
				const Item& item = f.menu->items[f.index];
				item.open(item.arg);
			}
			break;
		}

		case Kind::page:
		{
			buildPage(f);
			if (e.key == Key::up && f.top > 0) f.top--;
			else if (e.key == Key::down)
			{
				const uint8_t rows = pageRows(f.page == PageId::setting);
				if (lineCount > rows && f.top < lineCount - rows) f.top++;
			}
			else if (e.repeat) break;
			else if (isBack(e.key))
			{
				if (f.page == PageId::wifiJoin) wifiLoad();		// Show what is in use now
				pop();
			}
			else if ((isSelect(e.key) || e.key == Key::right) && f.page == PageId::setting)
			{
				openEditor(static_cast<Setting>(f.index));
			}
			break;
		}

		case Kind::edit:
			if (e.key == Key::up) adjustValue(+1, e.heldMs);
			else if (e.key == Key::down) adjustValue(-1, e.heldMs);
			else if (e.repeat) break;
			else if (e.key == Key::back) pop();
			else if (isSelect(e.key)) editorDone();
			break;

		case Kind::text:
			textKey(e);
			break;

		case Kind::confirm:
			if (e.repeat) break;
			if (isSelect(e.key) && confirmYes) confirmYes();
			else if (isBack(e.key)) pop();
			break;

		case Kind::result:
			if (!e.repeat) pop();
			break;
		}
		dirty = true;
	}

	// Keep the scroll position inside the page (live pages can get shorter)
	void settlePage(Frame& f)
	{
		const uint8_t rows = pageRows(f.page == PageId::setting);
		if (lineCount <= rows) f.top = 0;
		else if (f.top > lineCount - rows) f.top = lineCount - rows;
	}

	// ==========================================================================================
	// Drawing
	// ==========================================================================================
	void draw()
	{
		g().clearDisplay();
		g().setTextColor(SH110X_WHITE);
		g().setTextSize(1);
		if (safe)
		{
			drawHeader("SAFE MODE");
			drawRow(0, "Repeated crashes:");
			drawRow(1, "WiFi + OTA only,");
			drawRow(2, "NO CAN. Upload a");
			drawRow(3, "fixed build.");
			drawRow(4, net::wifiConnected() ? WiFi.localIP().toString().c_str() : "WiFi connecting");
			display::show();
			return;
		}

		Frame& f = top();
		switch (f.kind)
		{
		case Kind::status:
			drawHeader(PAGE_TITLES[f.index]);
			switch (f.index)
			{
			case 0: drawBattery(); break;
			case 1: drawCells(); break;
			case 2: drawBms(); break;
			case 3: drawCan(); break;
			case 4: drawNetwork(); break;
			default: drawSystem(); break;
			}
			break;
		case Kind::menu:
			drawHeader(f.menu->title);
			drawMenu(f);
			break;
		case Kind::edit:
			drawHeader(settings::info(editor.setting).label);
			drawEditor();
			break;
		case Kind::text:
			drawHeader(textEd.title);
			drawText();
			break;
		case Kind::confirm:
			drawHeader(confirmTitle);
			for (uint8_t i = 0; i < 4; i++) drawRow(i, confirmLines[i]);
			drawFooter(confirmLines[3][0] ? "" : "SET yes    BACK no");
			break;
		case Kind::result:
			drawHeader(resultTitle);
			for (uint8_t i = 0; i < 3; i++) drawRow(i, resultLines[i]);
			break;
		case Kind::page:
			switch (f.page)
			{
			case PageId::wifiStatus: drawHeader("WiFi"); drawWifiStatus(); break;
			case PageId::wifiJoin: drawHeader("Connect"); drawWifiJoin(); break;
			default:
			{
				buildPage(f);
				settlePage(f);
				const char* title = f.page == PageId::setting ? settings::info(static_cast<Setting>(f.index)).label
								  : f.page == PageId::canReceived ? "CAN received"
								  : f.page == PageId::canSent ? "CAN sent" : "Counters";
				drawHeader(title);
				const bool settingPage = f.page == PageId::setting;
				drawScrolling(f.top, pageRows(settingPage));
				if (settingPage) drawSettingValueRow(static_cast<Setting>(f.index));
				break;
			}
			}
			break;
		}
		display::show();
	}
}

namespace ui
{
	uint32_t msSinceKey()
	{
		return millis() - lastActivity;
	}

	void begin(bool safeMode)
	{
		safe = safeMode;
		buildMenus();
		lastActivity = millis();
		dirty = true;
	}

	void loop()
	{
		const uint32_t now = millis();
		KeyEvent e;
		while (buttons::next(e))
		{
			if (!e.repeat)
			{
				LOGD("Key: %s", buttons::name(e.key));
			}
			lastActivity = now;
			if (!display::awake())
			{
				// The press that wakes the screen does nothing else.
				display::setAwake(true);
				goHome();
				discardKeys();
				break;
			}
			onKey(e);
		}

		if (!display::present() || !display::awake())
		{
			return;
		}

		// Sleep after the timeout (saves the OLED), back to the first page so waking is predictable.
		const int32_t timeout = settings::value(S_SCREEN_TIMEOUT);
		if (timeout && now - lastActivity >= static_cast<uint32_t>(timeout) * 1000UL)
		{
			goHome();
			stack[0].index = 0;
			display::setAwake(false);
			return;
		}

		// millis() again, not now: a key handled above may have run the action and shown its result after
		// now was taken, and "now - resultShownAt" would wrap and hide the result at once.
		if (top().kind == Kind::result && millis() - resultShownAt >= RESULT_SHOW_MS)
		{
			pop();
		}

		// The activity arrows: redraw as soon as one should appear or go
		const bool tx = recent(battery::lastTxMs(), now);
		const bool rx = recent(battery::lastRxMs(), now);
		if (tx != txShown || rx != rxShown)
		{
			txShown = tx;
			rxShown = rx;
			dirty = true;
		}

		if (dirty || now - lastDraw >= REDRAW_MS)
		{
			draw();
			lastDraw = now;
			dirty = false;
		}
	}
}
