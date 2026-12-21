#include "Buttons.h"

#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "config.h"
#include "pins.h"
#include "Log.h"

namespace
{
	constexpr uint32_t SAMPLE_MS = 10;
	constexpr uint8_t DEBOUNCE_SAMPLES = 3;			// 30ms stable
	constexpr uint32_t REPEAT_DELAY_MS = 450;
	constexpr uint32_t REPEAT_SLOW_MS = 120;
	constexpr uint32_t REPEAT_FAST_MS = 50;
	constexpr uint32_t FAST_AFTER_MS = 2000;

	struct Input
	{
		int pin;
		Key key;
		bool repeats;
		uint8_t stableCount = 0;
		bool pressed = false;
		uint32_t pressedAt = 0;
		uint32_t lastRepeat = 0;
	};

	Input inputs[] = {
		{ PIN_KEY_UP, Key::up, true },
		{ PIN_KEY_DOWN, Key::down, true },
		{ PIN_KEY_LEFT, Key::left, true },
		{ PIN_KEY_RIGHT, Key::right, true },
		{ PIN_KEY_MID, Key::mid, false },
		{ PIN_KEY_SET, Key::set, false },
		{ PIN_KEY_BACK, Key::back, false },
	};

	QueueHandle_t queue = nullptr;
	esp_timer_handle_t timer = nullptr;

	void post(Key key, bool repeat, uint32_t heldMs)
	{
		KeyEvent event{ key, repeat, heldMs };
		xQueueSend(queue, &event, 0);	// Drop if full rather than block the timer task
	}

	void sample(void*)
	{
		const uint32_t now = millis();
		for (Input& in : inputs)
		{
			const bool level = digitalRead(in.pin) == LOW;	// Active low: COM is ground
			if (level != in.pressed)
			{
				if (++in.stableCount >= DEBOUNCE_SAMPLES)
				{
					in.pressed = level;
					in.stableCount = 0;
					if (level)
					{
						in.pressedAt = now;
						in.lastRepeat = now;
						post(in.key, false, 0);
					}
				}
			}
			else
			{
				in.stableCount = 0;
				if (in.pressed && in.repeats)
				{
					const uint32_t held = now - in.pressedAt;
					const uint32_t period = held >= FAST_AFTER_MS ? REPEAT_FAST_MS : REPEAT_SLOW_MS;
					if (held >= REPEAT_DELAY_MS && now - in.lastRepeat >= period)
					{
						in.lastRepeat = now;
						post(in.key, true, held);
					}
				}
			}
		}
	}
}

namespace buttons
{
	void begin()
	{
		if (!ENABLE_BUTTONS)
		{
			return;
		}
		for (Input& in : inputs)
		{
			pinMode(in.pin, INPUT_PULLUP);		// Every key is a switch to COM (GND)
		}
		queue = xQueueCreate(16, sizeof(KeyEvent));

		const esp_timer_create_args_t args = {
			.callback = sample,
			.arg = nullptr,
			.dispatch_method = ESP_TIMER_TASK,
			.name = "buttons",
			.skip_unhandled_events = true,
		};
		esp_timer_create(&args, &timer);
		esp_timer_start_periodic(timer, SAMPLE_MS * 1000);
		LOGF("Buttons ready");
	}

	void inject(Key key)
	{
		if (queue)
		{
			post(key, false, 0);
		}
	}

	bool next(KeyEvent& event)
	{
		return queue && xQueueReceive(queue, &event, 0) == pdTRUE;
	}

	const char* name(Key key)
	{
		switch (key)
		{
		case Key::up: return "UP";
		case Key::down: return "DOWN";
		case Key::left: return "LEFT";
		case Key::right: return "RIGHT";
		case Key::mid: return "MID";
		case Key::set: return "SET";
		case Key::back: return "BACK";
		}
		return "?";
	}
}
