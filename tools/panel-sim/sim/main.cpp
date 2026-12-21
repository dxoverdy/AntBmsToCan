/*
main.cpp - plays a scripted tour of key presses through the real src/Ui.cpp and saves each
screen as a frame (PGM) plus an index line: file, how long to show it (ms), still name, caption.

	panel-sim <output folder>
*/
#include <string>
#include <sys/stat.h>

#include "Sim.h"
#include "Settings.h"
#include "Ui.h"

namespace sim
{
	void setStart(uint32_t ms);
}

namespace
{
	std::string outDir;
	FILE* indexFile = nullptr;
	int frameCount = 0;

	void writeFrame(const uint8_t* pixels, const char* caption, int showMs, const char* still)
	{
		char name[32];
		snprintf(name, sizeof(name), "frame%03d.pgm", frameCount++);
		FILE* f = fopen((outDir + "/" + name).c_str(), "wb");
		if (!f) { perror(name); exit(1); }
		fprintf(f, "P5\n%d %d\n255\n", sim::W, sim::H);
		for (int i = 0; i < sim::W * sim::H; i++) fputc(pixels[i] ? 255 : 0, f);
		fclose(f);
		fprintf(indexFile, "%s\t%d\t%s\t%s\n", name, showMs, still ? still : "", caption);
	}

	void tick(uint32_t ms)
	{
		for (uint32_t t = 0; t < ms; t += 10)
		{
			sim::nowMs += 10;
			ui::loop();
		}
	}

	// Run on to just after a CAN cycle, so the -> arrow is showing (or to mid-second, so neither is)
	void toPhase(uint32_t phase)
	{
		while (sim::nowMs % 1000 != phase) { sim::nowMs++; }
		tick(10);
	}

	void press(Key key, uint32_t settleMs = 200)
	{
		sim::pushKey(key, false, 0);
		tick(settleMs);
	}

	void presses(Key key, int n)
	{
		for (int i = 0; i < n; i++) press(key);
	}

	// Snapshot what the panel is showing now.
	void snap(const char* caption, int showMs = 900, const char* still = nullptr)
	{
		writeFrame(sim::shown, caption, showMs, still);
	}
}

namespace sim
{
	void onShow() {}
}

int main(int argc, char** argv)
{
	if (argc < 2) { fprintf(stderr, "usage: %s <output folder>\n", argv[0]); return 2; }
	outDir = argv[1];
	mkdir(outDir.c_str(), 0755);
	indexFile = fopen((outDir + "/index.tsv").c_str(), "w");
	if (!indexFile) { perror("index.tsv"); return 1; }

	sim::nowMs = ((3 * 24 + 4) * 3600 + 32 * 60) * 1000UL;
	sim::setStart(sim::nowMs);
	settings::begin();
	ui::begin(false);
	tick(600);

	// 1. Status pages, LEFT/RIGHT
	toPhase(100); snap("Battery: SOC, volts, amps", 2600, "battery");
	press(Key::right); toPhase(100); snap("RIGHT: every cell, as bars", 2600, "cells");
	press(Key::right); toPhase(600); snap("RIGHT: BMS details", 2200, "bms");
	press(Key::right); toPhase(100); snap("RIGHT: CAN to the inverter", 2600, "can");
	press(Key::right); toPhase(600); snap("RIGHT: network", 1800, "network");
	press(Key::right); toPhase(600); snap("RIGHT: system", 1800, "system");
	press(Key::right);
	press(Key::set); snap("SET: the menu", 2000, "menu");

	// 2. Inverter -> SMILE5
	press(Key::set); snap("Inverter settings", 2000, "inverter-menu");
	press(Key::set); snap("SET: what the setting does", 2600, "setting-help");
	presses(Key::down, 4); snap("DOWN scrolls to the value", 1400);
	presses(Key::down, 6); snap("...the value and default", 2200, "setting-value");
	press(Key::set); snap("SET: change it", 1400);
	presses(Key::up, 2); snap("UP/DOWN: SMILE5", 1800, "editor");
	press(Key::set); snap("SET: are you sure?", 2400, "confirm");
	press(Key::set); snap("Saved - CAN restarts", 1800);
	tick(4200);
	press(Key::back); snap("The inverter menu", 1800);
	press(Key::back);

	// 3. Battery limits
	press(Key::down); press(Key::set); snap("Battery settings", 2200, "battery-menu");
	press(Key::down); press(Key::set); snap("Charge voltage per cell", 1800, "cvl");
	presses(Key::down, 10); snap("Shown as a pack voltage too", 2000);
	press(Key::back); press(Key::back);

	// 4. Debugging
	presses(Key::down, 3); press(Key::set); snap("Debugging", 2200, "debug-menu");
	press(Key::set); toPhase(100); snap("CAN received from the SMILE5", 2600, "can-received");
	press(Key::back); press(Key::down); press(Key::set); snap("CAN sent: the last cycle", 2400, "can-sent");
	presses(Key::down, 6); snap("All 29-bit frames", 1600);
	press(Key::back); press(Key::down); press(Key::set); snap("Counters", 2200, "counters");
	press(Key::back); press(Key::down); press(Key::set); snap("Test battery: bench testing", 2400, "test-battery");
	press(Key::set); press(Key::up); press(Key::set); snap("Confirm: pretend BMS on", 1800);
	press(Key::set); tick(4200);
	press(Key::back); press(Key::down); press(Key::set); press(Key::set);
	presses(Key::down, 49); snap("Test SOC: 50%", 1400);
	press(Key::set); tick(4200); press(Key::back);
	press(Key::back); press(Key::back);
	toPhase(100); snap("T: the test battery is on", 2600, "battery-test");
	press(Key::right); press(Key::right); press(Key::right); toPhase(100); snap("CAN page in SMILE5 mode", 2600, "can-smile5");

	// 5. WiFi
	press(Key::set); presses(Key::down, 5); press(Key::set); snap("WiFi & name", 2200, "wifi-menu");

	fclose(indexFile);
	fprintf(stderr, "%d frames\n", frameCount);
	return 0;
}
