/*
SettingsDoc.cpp - writes docs/settings.md from the real settings table (src/Settings.cpp), so the
reference can never drift from the firmware.  Built and run by tools/panel-sim/build.sh.
*/
#include <Arduino.h>
#include "Settings.h"

SerialShim Serial;
EspShim ESP;
namespace sim { uint32_t nowMs = 0; }
void logPrintf(const char*, ...) {}

int main(int argc, char** argv)
{
	if (argc < 2) { fprintf(stderr, "usage: %s <settings.md>\n", argv[0]); return 2; }
	FILE* f = fopen(argv[1], "w");
	if (!f) { perror(argv[1]); return 1; }
	settings::begin();
	fprintf(f, "# Settings reference\n\n");
	fprintf(f, "Generated from the settings table in `src/Settings.cpp` by `tools/panel-sim/build.sh` - don't edit by hand.\n\n");
	fprintf(f, "Every setting can be changed on the front panel (Menu -> *group*), on the web panel (Settings), with the web API "
			   "(`POST /api/settings` with `key=raw value`) or over Modbus TCP (holding register = Reg).  **Raw** values are whole "
			   "numbers in the unit shown with the decimal point removed: Charge A 40.0 A is raw `400`.  Defaults come from "
			   "`include/config.h`.  Settings are kept in flash, except **Debugging**, which is back to its default at every start.\n\n");
	fprintf(f, "Flags: **confirm** = the panel asks before changing it (it changes what the inverter is told); "
			   "**restart** = takes effect after a restart; **not kept** = never saved.\n\n");
	// Menu by menu (settings added later sit at the end of the table but belong in their menu)
	const char* const GROUPS[] = { "Inverter", "Battery", "BMS link", "CAN", "Device", "Debugging" };
	for (const char* group : GROUPS)
	{
		fprintf(f, "\n## %s\n\n| Reg | Key | Panel label | Range | Default | Flags |\n|---|---|---|---|---|---|\n", group);
		for (uint8_t j = 0; j < SETTING_COUNT; j++)
		{
			const Setting t = static_cast<Setting>(j);
			if (strcmp(group, settings::group(t)) != 0) continue;
			const SettingInfo& jn = settings::info(t);
			char lo[32], hi[32], def[32], range[160] = "";
			settings::format(t, jn.min, lo, sizeof(lo));
			settings::format(t, jn.max, hi, sizeof(hi));
			settings::format(t, jn.def, def, sizeof(def));
			if (jn.type == SettingType::choice)
			{
				for (int32_t c = jn.min; c <= jn.max; c++)
				{
					char part[40];
					snprintf(part, sizeof(part), "%s%ld = %s", c > jn.min ? ", " : "", static_cast<long>(c), jn.choices[c]);
					strncat(range, part, sizeof(range) - strlen(range) - 1);
				}
			}
			else if (jn.type == SettingType::onOff) snprintf(range, sizeof(range), "0 = Off, 1 = On");
			else snprintf(range, sizeof(range), "%s to %s (raw %ld to %ld)", lo, hi, static_cast<long>(jn.min), static_cast<long>(jn.max));
			char flags[48] = "";
			if (jn.flags & SF_CONFIRM) strcat(flags, "confirm ");
			if (jn.flags & SF_RESTART) strcat(flags, "restart ");
			if (jn.flags & SF_VOLATILE) strcat(flags, "not kept");
			fprintf(f, "| %u | `%s` | %s | %s | %s (raw %ld) | %s |\n", j, jn.key, jn.label, range, def, static_cast<long>(jn.def), flags);
		}
		fprintf(f, "\n");
		for (uint8_t j = 0; j < SETTING_COUNT; j++)
		{
			const Setting t = static_cast<Setting>(j);
			if (strcmp(group, settings::group(t)) != 0) continue;
			fprintf(f, "**%s** (`%s`) - %s\n\n", settings::info(t).label, settings::info(t).key, settings::info(t).help);
		}
	}
	fclose(f);
	return 0;
}
