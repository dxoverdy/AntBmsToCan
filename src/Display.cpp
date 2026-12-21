#include "Display.h"

#include <Wire.h>

#include "pins.h"
#include "Log.h"

namespace
{
	constexpr uint8_t OLED_I2C_ADDRESS = 0x3C;

	Adafruit_SH1106G oled(display::WIDTH, display::HEIGHT, &Wire, PIN_OLED_RESET);
	bool isPresent = false;
	bool isAwake = true;
}

namespace display
{
	void begin()
	{
		Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
		isPresent = oled.begin(OLED_I2C_ADDRESS, true);
		if (!isPresent)
		{
			LOGF("OLED not found at 0x%02X - continuing without a display", OLED_I2C_ADDRESS);
			return;
		}
		oled.clearDisplay();
		oled.setTextColor(SH110X_WHITE);
		oled.setTextSize(1);
		oled.setTextWrap(false);
		oled.display();
	}

	bool present()
	{
		return isPresent;
	}

	Adafruit_SH1106G& gfx()
	{
		return oled;
	}

	void show()
	{
		if (isPresent && isAwake)
		{
			oled.display();
		}
	}

	void setAwake(bool awake)
	{
		if (awake == isAwake || !isPresent)
		{
			isAwake = awake;
			return;
		}
		isAwake = awake;
		oled.oled_command(awake ? SH110X_DISPLAYON : SH110X_DISPLAYOFF);
		if (awake)
		{
			oled.display();
		}
	}

	bool awake()
	{
		return isAwake;
	}

	void showOta(const char* status, int percent)
	{
		if (!isPresent)
		{
			return;
		}
		setAwake(true);
		oled.clearDisplay();
		oled.setTextColor(SH110X_WHITE);
		oled.setCursor(0, 0);
		oled.print("Firmware update");
		oled.drawFastHLine(0, 9, WIDTH, SH110X_WHITE);
		oled.setCursor(0, 16);
		oled.print(status);
		if (percent >= 0)
		{
			oled.drawRect(0, 34, WIDTH, 12, SH110X_WHITE);
			oled.fillRect(2, 36, ((WIDTH - 4) * percent) / 100, 8, SH110X_WHITE);
			oled.setCursor(0, 52);
			oled.printf("%d%%", percent);
		}
		oled.display();
	}
}
