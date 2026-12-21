// Host shim: microseconds since boot, from the simulated clock.
#pragma once
#include <Arduino.h>
inline int64_t esp_timer_get_time() { return static_cast<int64_t>(sim::nowMs) * 1000; }
