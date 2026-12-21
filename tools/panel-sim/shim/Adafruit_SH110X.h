// Host shim of Adafruit_SH1106G: a 128x64 1-bit framebuffer drawn the way Adafruit_GFX draws
// (classic 5x7 font, sizes 1 and up, no wrap), so screens come out pixel-for-pixel as on the OLED.
#pragma once
#include <Arduino.h>

#define SH110X_BLACK 0
#define SH110X_WHITE 1
#define SH110X_INVERSE 2
#define SH110X_DISPLAYOFF 0xAE
#define SH110X_DISPLAYON 0xAF

class Adafruit_SH1106G
{
public:
	static constexpr int16_t W = 128;
	static constexpr int16_t H = 64;

	void clearDisplay() { memset(_buf, 0, sizeof(_buf)); }
	void display();						// Copies the buffer to what the "panel" shows
	void oled_command(uint8_t) {}
	void setTextSize(uint8_t size) { _size = size ? size : 1; }
	void setTextWrap(bool) {}
	void setCursor(int16_t x, int16_t y) { _cx = x; _cy = y; }
	void setTextColor(uint16_t c) { _fg = _bg = c; }
	void setTextColor(uint16_t c, uint16_t bg) { _fg = c; _bg = bg; }

	void drawPixel(int16_t x, int16_t y, uint16_t c);
	void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t c) { fillRect(x, y, w, 1, c); }
	void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t c) { fillRect(x, y, 1, h, c); }
	void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c);
	void drawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c);

	size_t write(uint8_t c);
	size_t print(const char* s);
	size_t print(char c) { return write(static_cast<uint8_t>(c)); }
	size_t print(int v) { return printf("%d", v); }
	size_t print(unsigned v) { return printf("%u", v); }
	size_t print(long v) { return printf("%ld", v); }
	size_t print(unsigned long v) { return printf("%lu", v); }
	size_t print(double v) { return printf("%.2f", v); }
	size_t printf(const char* fmt, ...) __attribute__((format(printf, 2, 3)));

	const uint8_t* buffer() const { return _buf; }	// 1 byte per pixel, row-major

private:
	void drawChar(int16_t x, int16_t y, uint8_t c);
	uint8_t _buf[W * H] = {};
	int16_t _cx = 0, _cy = 0;
	uint16_t _fg = SH110X_WHITE, _bg = SH110X_WHITE;
	uint8_t _size = 1;
};
