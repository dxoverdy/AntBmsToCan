// Adafruit_SH1106G shim: drawing exactly as Adafruit_GFX does for the classic font.
#include <Adafruit_SH110X.h>
#include "Sim.h"
#include "glcdfont.h"

void Adafruit_SH1106G::drawPixel(int16_t x, int16_t y, uint16_t c)
{
	if (x < 0 || y < 0 || x >= W || y >= H) return;
	uint8_t& p = _buf[y * W + x];
	p = c == SH110X_INVERSE ? !p : (c ? 1 : 0);
}

void Adafruit_SH1106G::fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c)
{
	for (int16_t j = y; j < y + h; j++)
		for (int16_t i = x; i < x + w; i++) drawPixel(i, j, c);
}

void Adafruit_SH1106G::drawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c)
{
	drawFastHLine(x, y, w, c);
	drawFastHLine(x, y + h - 1, w, c);
	drawFastVLine(x, y, h, c);
	drawFastVLine(x + w - 1, y, h, c);
}

// Adafruit_GFX::drawChar, classic font (each pixel a size x size block).  setTextColor(c) sets bg == fg: only the glyph's
// set pixels are drawn (transparent background), which is what Ui.cpp relies on for inverse rows.
void Adafruit_SH1106G::drawChar(int16_t x, int16_t y, uint8_t c)
{
	if (x >= W || y >= H || x + 6 * _size - 1 < 0 || y + 8 * _size - 1 < 0) return;
	unsigned ch = c;
	if (ch >= 176) ch++;		// Adafruit's 'classic' (non-CP437) charset quirk
	for (int8_t i = 0; i < 5; i++)
	{
		uint8_t line = font[ch * 5 + i];
		for (int8_t j = 0; j < 8; j++, line >>= 1)
		{
			if (line & 1) fillRect(x + i * _size, y + j * _size, _size, _size, _fg);
			else if (_bg != _fg) fillRect(x + i * _size, y + j * _size, _size, _size, _bg);
		}
	}
	if (_bg != _fg) fillRect(x + 5 * _size, y, _size, 8 * _size, _bg);
}

size_t Adafruit_SH1106G::write(uint8_t c)
{
	if (c == '\n') { _cx = 0; _cy += 8 * _size; }
	else if (c != '\r') { drawChar(_cx, _cy, c); _cx += 6 * _size; }		// setTextWrap(false)
	return 1;
}

size_t Adafruit_SH1106G::print(const char* s)
{
	size_t n = 0;
	while (s && *s) n += write(static_cast<uint8_t>(*s++));
	return n;
}

size_t Adafruit_SH1106G::printf(const char* fmt, ...)
{
	char text[128];
	va_list a;
	va_start(a, fmt);
	vsnprintf(text, sizeof(text), fmt, a);
	va_end(a);
	return print(text);
}

void Adafruit_SH1106G::display()
{
	memcpy(sim::shown, _buf, sizeof(_buf));
	sim::onShow();
}
